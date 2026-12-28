"""Validate reporting through pipes and a real stderr PTY, using only small CPU work."""

import errno
import fcntl
import json
import os
import pty
import re
import selectors
import struct
import subprocess
import sys
import tempfile
import termios
import time
from pathlib import Path

CONFIG = None

WORKLOAD = [
    "--benchmark_counts=64,128",
    "--benchmark_reference=64",
    "--benchmark_memory_budget_mib=32",
    "--benchmark_allow_extrapolation=false",
]

CASE = [
    "--benchmark_format=json",
    "--benchmark_out=stdout",
    "--benchmark_filter=^cpu/scintillation_frame/30$",
    "--benchmark_min_time=1x",
    *WORKLOAD,
]


def environment(extra=None):
    result = {
        key: value
        for key, value in os.environ.items()
        if not key.startswith("BENCHMARK_")
    }
    result.update(extra or {})
    return result


def run(executable, arguments, extra=None, expected=0):
    configuration = (
        []
        if any(value in ("legend", "--benchmark_legend") for value in arguments)
        else [f"--config={CONFIG}"]
    )
    result = subprocess.run(
        [executable, *configuration, *arguments],
        capture_output=True,
        check=False,
        env=environment(extra),
        timeout=20,
    )
    assert result.returncode == expected, (arguments, result.stdout, result.stderr)
    assert b"\x1b[" not in result.stderr, result.stderr
    return result


def rows(document, expected):
    iterations = [
        row for row in document["benchmarks"] if row["run_type"] == "iteration"
    ]
    aggregates = [
        row for row in document["benchmarks"] if row["run_type"] == "aggregate"
    ]
    assert len(iterations) == expected, iterations
    assert [row["repetition_index"] for row in iterations] == list(range(expected))
    for row in iterations:
        raw_iteration(row, expected)
    aggregate_rows(aggregates, expected)


def aggregate_rows(aggregates, expected):
    if expected > 1:
        assert {row["aggregate_name"] for row in aggregates} == {
            "mean",
            "median",
            "stddev",
            "cv",
        }
        assert all(not any(key.startswith("raw_") for key in row) for row in aggregates)
    else:
        assert not aggregates


def raw_iteration(row, expected):
    assert row["repetitions"] == expected
    assert row["raw_iterations"] == row["iterations"] == 1
    assert row["raw_operations"] == row["operations_per_batch"] == 256
    assert row["raw_native_cpu_total_seconds"] > 0
    assert row["raw_reported_elapsed_total_seconds"] > 0
    assert row["cpu_seconds_per_operation"] > 0


def repetition_trials():
    return [
        ({}, [], 7, "config"),
        ({"BENCHMARK_REPETITIONS": "2"}, [], 2, "BENCHMARK_REPETITIONS"),
        (
            {"BENCHMARK_REPETITIONS": "2147483648"},
            ["--benchmark_repetitions=1"],
            1,
            "CLI (last value)",
        ),
        (
            {"BENCHMARK_REPETITIONS": "2"},
            ["--benchmark_repetitions=3"],
            3,
            "CLI (last value)",
        ),
        (
            {"BENCHMARK_REPETITIONS": "invalid"},
            ["--benchmark_repetitions=2"],
            2,
            "CLI (last value)",
        ),
        (
            {"BENCHMARK_REPETITIONS": ""},
            ["--benchmark_repetitions=2"],
            2,
            "CLI (last value)",
        ),
        (
            {"BENCHMARK_REPETITIONS": "0"},
            ["--benchmark_repetitions=2", "--benchmark_repetitions=3"],
            3,
            "CLI (last value)",
        ),
    ]


def repetitions(executable):
    for extra, flags, count, source in repetition_trials():
        result = run(executable, CASE + flags, extra)
        assert b"\x1b" not in result.stdout
        document = json.loads(result.stdout)
        rows(document, count)
        context = document["context"]
        assert context["msc_benchmark_repetitions_input"] == str(count)
        assert context["msc_benchmark_repetitions_source"] == source
        counters(context, 1)
        assert context["msc_progress_mode"] == "bounded_messages"
        assert context["msc_progress_live_reporting"] == "false"
        assert context["msc_progress_refresh_interval_seconds"] == "0"
        assert context["gpu_status"] == "not_initialized"
        assert not any(key.startswith(("gl_", "glsl_", "glfw_")) for key in context)
        assert result.stderr.count(b"MSC benchmark started:") == 1
        assert result.stderr.count(b"MSC benchmark completed:") == 1
        assert len(result.stderr.splitlines()) <= 8, result.stderr


def invalid_repetitions(executable):
    invalid = [
        "",
        "bad",
        "0",
        "-2",
        "2.5",
        "2x",
        "+2",
        " 2",
        "2147483648",
        "999999999999999999999",
    ]
    for value in invalid:
        result = run(executable, CASE, {"BENCHMARK_REPETITIONS": value}, expected=1)
        assert b"benchmark_repetitions" in result.stderr, result.stderr
        assert b"MSC benchmark started:" not in result.stderr
        assert not result.stdout
    for flag in [
        "--benchmark_repetitions",
        *[f"--benchmark_repetitions={value}" for value in invalid],
    ]:
        for mode in [
            "--help",
            "--benchmark_format=none",
            "--benchmark_list_tests=true",
        ]:
            result = run(executable, [mode, flag], expected=1)
            assert b"benchmark_repetitions" in result.stderr
            assert b"MSC benchmark started:" not in result.stderr


def no_work(executable):
    for mode in [
        "--help",
        "--version",
        "--benchmark_legend",
        "--benchmark_format=none",
        "--benchmark_out=none",
        "--benchmark_list_tests=true",
    ]:
        result = run(
            executable, [mode], {"BENCHMARK_COLOR": "", "BENCHMARK_REPETITIONS": "bad"}
        )
        assert b"\x1b" not in result.stdout
        assert b"MSC benchmark" not in result.stderr
    result = run(
        executable, CASE + ["--benchmark_filter=^nothing_matches$"], expected=1
    )
    assert b"MSC benchmark" not in result.stderr
    assert b"no benchmark measurements" in result.stderr
    assert json.loads(result.stdout)["benchmarks"] == []


def invalid_output(executable):
    trials = [
        ["--benchmark_format=console,json", "--benchmark_out=stdout"],
        ["--benchmark_format=json", f"--benchmark_out={executable}"],
    ]
    for arguments in trials:
        result = run(executable, [*arguments, *WORKLOAD], expected=1)
        assert b"MSC benchmark" not in result.stderr
        assert not result.stdout


def read_chunk(descriptor):
    try:
        return os.read(descriptor, 8192)
    except OSError as error:
        if error.errno == errno.EIO:
            return b""  # Linux PTY EOF after the slave closes.
        raise


def drain_streams(process, pipe, master):
    output, errors = bytearray(), bytearray()
    observed_live = False
    deadline = time.monotonic() + 20
    with selectors.DefaultSelector() as selector:
        selector.register(pipe, selectors.EVENT_READ, output)
        selector.register(master, selectors.EVENT_READ, errors)
        while selector.get_map():
            assert time.monotonic() < deadline, "Timed out draining benchmark pipes/PTY"
            for key, _ in selector.select(timeout=0.1):
                chunk = read_chunk(key.fd)
                if not chunk:
                    selector.unregister(key.fileobj)
                    continue
                key.data.extend(chunk)
                if key.fd == master and re.search(rb" \| (cpu|gpu)/", key.data):
                    observed_live = observed_live or (
                        process.poll() is None and not output
                    )
        process.wait(timeout=2)
    return bytes(output), bytes(errors), observed_live


def collect(process, master):
    output, errors, observed_live = drain_streams(process, process.stdout, master)
    assert process.returncode == 0, errors
    assert observed_live, (output, errors)
    return output, errors


def live_arguments():
    return [
        f"--config={CONFIG}",
        *CASE,
        "--benchmark_min_time=1.5s",
        "--benchmark_repetitions=2",
    ]


def terminal_run(executable, arguments=None):
    master, slave = pty.openpty()
    process = None
    try:
        process = subprocess.Popen(
            [executable, *(arguments if arguments is not None else live_arguments())],
            stdout=subprocess.PIPE,
            stderr=slave,
            env=environment({"TERM": "dumb", "BENCHMARK_COLOR": "false"}),
        )
        os.close(slave)
        slave = -1
        return collect(process, master)
    finally:
        if process is not None:
            if process.poll() is None:
                process.kill()
            process.wait(timeout=5)
            process.stdout.close()
        os.close(master)
        if slave >= 0:
            os.close(slave)


def live_progress(executable):
    output, errors = terminal_run(executable)
    document = json.loads(output)
    context = document["context"]
    assert context["msc_progress_mode"] == "interactive_timer"
    assert context["msc_progress_live_reporting"] == "true"
    assert context["msc_progress_refresh_interval_seconds"] == "0.25"
    assert b"\x1b" not in output
    progress_line(errors)
    assert b"[1/1; 0 done]" in errors, errors
    assert b"[1/1; 1 done]" in errors, errors
    assert b" | cpu/scintillation_frame/30" in errors, errors
    elapsed = [float(value) for value in re.findall(rb"\] ([0-9]+\.[0-9])s", errors)]
    assert len(elapsed) >= 4, errors
    assert elapsed == sorted(elapsed), elapsed
    assert elapsed[-1] >= 3, elapsed
    assert elapsed[-1] - elapsed[-2] < 2, elapsed
    running = re.findall(rb"\] ([0-9.]+)s \| cpu/", errors)
    times = [float(value) for value in running]
    assert len(times) - 1 > times[-1] - times[0], times
    assert len(times) <= 4 * (times[-1] - times[0]) + 3, times
    assert b" | cpu/" not in errors[errors.index(b" | completed") :]
    assert b"repetition" not in errors, errors
    counters(context, 1)


def progress_line(errors, total=1):
    normalized = errors.replace(b"\r\n", b"\n")
    end = normalized.index(b"\n", normalized.index(b" | completed"))
    progress = normalized[: end + 1]
    assert progress.count(b"\n") == 1, progress
    frames = progress.split(b"\r\x1b[2K")
    assert frames[0] == b"", frames
    assert frames[1].startswith(f"MSC [0/{total}; 0 done] ".encode())
    assert frames[-1].endswith(b" | completed\n")
    for frame in frames[1:]:
        assert len(frame.rstrip(b"\n")) <= 80, frame
        assert b"\x1b" not in frame, frame


def counters(context, expected):
    assert context["msc_case_counter_version"] == "1"
    for key in ["total", "started", "done"]:
        assert context[f"msc_case_counter_{key}"] == str(expected), context


def filtered_counters(executable):
    trials = [
        ("^cpu/icrs_to_enu/", 1),
        ("^cpu/scintillation_frame/", 2),
        ("-^(gpu/|renderer/|owned/|cpu/icrs_to_enu/)", 4),
        ("^cpu/startup/pack_instances/", 2),
        ("^cpu/scintillation_frame/60$", 1),
    ]
    for expression, expected in trials:
        result = run(executable, CASE + [f"--benchmark_filter={expression}"])
        counters(json.loads(result.stdout)["context"], expected)
    result = run(executable, CASE + ["--benchmark_filter=["], expected=1)
    assert b"MSC benchmark" not in result.stderr
    assert b"regular expression" in result.stderr.lower(), result.stderr
    document = json.loads(result.stdout)
    counters(document["context"], 0)
    assert document["benchmarks"] == []


def all_argument_progress(probe):
    arguments = ["--benchmark_enable_random_interleaving=true"]
    output, errors = terminal_run(probe, arguments)
    document = json.loads(output)
    counters(document["context"], 2)
    progress_line(errors, total=2)
    assert b"gpu/production_render_passes/rays/4000000/12" in errors, errors
    assert b"gpu/production_render_passes/rays/4000000/24" in errors, errors
    done = [int(value) for value in re.findall(rb"; (\d+) done\]", errors)]
    assert done == sorted(done) and done[-1] == 2, done
    assert all(value <= 2 for value in done), done


def human_throughput(executable):
    result = run(
        executable,
        [
            "--benchmark_format=console",
            *CASE[1:],
            "--benchmark_repetitions=2",
            "--benchmark_console_width=240",
        ],
    )
    console = re.sub(rb"\x1b\[[0-9;]*m", b"", result.stdout)
    for text in [
        b"CPU ns/op",
        b"Elapsed ns/op",
        b"CPU ops/s",
        b"Elapsed ops/s",
        b"CPU time CV %",
        b"Elapsed time CV %",
        b"Prepare twinkle 1/30 s",
    ]:
        assert text in console, console
    for text in [b"ops/batch", b"OK/runs", b"Status", b"M ops/s", b"Repetitions:"]:
        assert text not in console, console
    assert b"across repetitions" not in console, console
    assert b"-- =" not in console, console
    assert b"measured repetitions passed" not in result.stderr
    data = next(
        line for line in console.splitlines() if b"Prepare twinkle 1/30 s" in line
    )
    cells = [cell.strip() for cell in data.split(b"|")]
    assert len(cells) == 7, cells
    assert all(
        re.fullmatch(rb"[0-9]{1,3}(?: [0-9]{3})*\.[0-9]{3}", cell)
        for cell in cells[1:3]
    )
    assert all(re.fullmatch(rb"[0-9 ]+\.[0-9]{3}", cell) for cell in cells[3:5])


def responsive_widths(executable):
    for width in [40, 80, 144, 240]:
        result = run(
            executable,
            [
                "--benchmark_format=console",
                *CASE[1:],
                "--benchmark_repetitions=1",
                f"--benchmark_console_width={width}",
            ],
        )
        console = re.sub(rb"\x1b\[[0-9;]*m", b"", result.stdout)
        assert all(len(line) <= width for line in console.splitlines()), console
        assert b"CPU ns/op" in console and b"CPU ops/s" in console, console


def missing_baseline_output(executable):
    with tempfile.TemporaryDirectory(prefix="msc-pty-baseline-") as temporary:
        baseline = Path(temporary) / "missing.json"
        destination = Path(temporary) / "report.json"
        result = run(
            executable,
            [
                "--benchmark_format=console,json",
                f"--benchmark_out={destination}",
                f"--benchmark_compare={baseline}",
                "--benchmark_compare_threshold_percent=2",
                "--benchmark_console_width=144",
                "--benchmark_repetitions=2",
                *CASE[2:],
            ],
        )
        assert b"Comparison skipped: baseline missing:" in result.stderr
        assert b"msc_bench legend" in result.stdout
        assert b"Prepare twinkle 1/30 s" in result.stdout
        assert b"\x1b[" in result.stdout
        assert not re.search(rb"\([+-][0-9.]+%\)", result.stdout)
        content = destination.read_bytes()
        assert b"\x1b" not in content
        document = json.loads(content)
        rows(document, 2)
        assert document["msc_comparison"]["reason"] == "baseline_missing"
        assert not baseline.exists()


def terminal_width(executable):
    master, slave = pty.openpty()
    process = None
    try:
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", 24, 40, 0, 0))
        process = subprocess.Popen(
            [
                executable,
                f"--config={CONFIG}",
                *CASE,
                "--benchmark_repetitions=1",
                "--benchmark_context=pty_padding=" + "x" * 32768,
            ],
            stdout=slave,
            stderr=subprocess.PIPE,
            env=environment({"COLUMNS": "120"}),
        )
        os.close(slave)
        slave = -1
        errors, output, _ = drain_streams(process, process.stderr, master)
        assert process.returncode == 0, errors
        assert len(output) > 65536, "Exercise PTY backpressure"
        assert json.loads(output)["context"]["msc_console_width_effective"] == "40"
    finally:
        if process is not None:
            if process.poll() is None:
                process.kill()
            process.wait(timeout=5)
            process.stderr.close()
        os.close(master)
        if slave >= 0:
            os.close(slave)


def legend(executable):
    result = run(executable, ["legend"], {"HOME": "", "XDG_CONFIG_HOME": ""})
    assert b"\x1b" not in result.stdout
    assert b"MSC benchmark started" not in result.stderr
    for term in [b"24 shared waves", b"Star rendering", b"Final image conversion"]:
        assert term in result.stdout
    run(executable, ["legend", "--help"], expected=1)


def registered_conditions(executable):
    for counts, total in [
        (None, 15),
        ("50000,1000000", 25),
        ("32,64,128", 35),
        ("32,64,128,256,512", 55),
    ]:
        flags = ["--benchmark_list_tests=true"]
        selected = ["1000000"] if counts is None else counts.split(",")
        if counts is not None:
            flags += [f"--benchmark_counts={counts}"]
        result = run(executable, flags)
        names = result.stdout.decode().splitlines()
        assert len(names) == total, names
        assert [name for name in names if name.startswith("cpu/icrs_to_enu/")] == [
            "cpu/icrs_to_enu/1000000"
        ], names
        for count in selected:
            assert (
                names.count(f"owned/star_replay/{count}/iterations:1/manual_time") == 1
            )
            for family in [
                "cpu/startup/pack_instances",
                "renderer/startup/instance_buffer_setup",
                "gpu/kernel/magnitude_to_flux",
                "gpu/kernel/perceived_colour",
                "gpu/kernel/vertex_light",
            ]:
                assert names.count(f"{family}/{count}/manual_time") == 1, names
            for condition, dimensions in [
                ("concentrated", "1280/720"),
                ("limitingmag2.5", "1280/720"),
                ("resolution", "1920/1080"),
            ]:
                name = (
                    f"gpu/render_workloads/render_passes/{condition}/"
                    f"{count}/{dimensions}/manual_time"
                )
                assert name not in names, names
        assert b"MSC benchmark started" not in result.stderr


def registered_fixed_filter(executable):
    result = run(
        executable,
        [
            "--benchmark_list_tests=true",
            "--benchmark_counts=32,64,128,256,512",
            "--benchmark_filter=-^cpu/scintillation_frame/60$",
        ],
    )
    assert len(result.stdout.decode().splitlines()) == 54, result.stdout
    assert b"MSC benchmark started" not in result.stderr


def main():
    global CONFIG
    with tempfile.TemporaryDirectory(prefix="msc-pty-config-") as temporary:
        CONFIG = str(Path(temporary) / "config.toml")
        Path(CONFIG).write_text(
            """[benchmarks]
allow_extrapolation=false
[benchmarks.framework]
min_time='0.5s'
min_warmup_time=0.0
repetitions=7
filter=''
enable_random_interleaving=false
dry_run=false
time_unit=''
perf_counters=[]
verbosity=0
[benchmarks.framework.context]
"""
        )
        trials()


def trials():
    executable = sys.argv[1]
    legend(executable)
    registered_conditions(executable)
    registered_fixed_filter(executable)
    responsive_widths(executable)
    missing_baseline_output(executable)
    terminal_width(executable)
    human_throughput(executable)
    repetitions(executable)
    invalid_repetitions(executable)
    no_work(executable)
    invalid_output(executable)
    filtered_counters(executable)
    live_progress(executable)
    all_argument_progress(sys.argv[2])


if __name__ == "__main__":
    main()
