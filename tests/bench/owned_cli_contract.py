"""Tiny worker scheduling/identity correctness checks, never performance evidence."""

import json
import subprocess
import sys


GL_KEYS = (
    "gpu_backend",
    "gl_vendor",
    "gl_renderer",
    "gl_version",
    "glsl_version",
    "glfw_version",
)


def invoke(executable, warmup, interleaving="false"):
    flags = [
        "--benchmark_format=json",
        "--benchmark_out=stdout",
        "--benchmark_counts=31",
        "--benchmark_reference=31",
        "--benchmark_memory_budget_mib=2048",
        "--benchmark_allow_extrapolation=false",
        "--benchmark_filter=^owned/",
        "--benchmark_min_time=2x",
        f"--benchmark_min_warmup_time={warmup}",
        "--benchmark_repetitions=7",
        f"--benchmark_enable_random_interleaving={interleaving}",
        "--benchmark_dry_run=false",
        "--benchmark_time_unit=",
        "--benchmark_perf_counters=",
        "--benchmark_context=",
        "--v=0",
    ]
    result = subprocess.run(
        [executable, *flags], capture_output=True, text=True, timeout=120
    )
    document = json.loads(result.stdout)
    return result, document


def reject_warmup(executable):
    result, document = invoke(executable, "0.000001")
    assert result.returncode == 1, (result.stdout, result.stderr)
    assert not document["msc_owned_workloads"]["observations"]
    assert "positive native warmup would add unreported replays" in result.stdout
    assert "gl_renderer" not in document["context"]
    assert all(row.get("error_occurred") for row in document["benchmarks"])


def pair_identity(document, pair, index):
    assert pair["case_id"] == "owned/star_replay/31/manual_time"
    assert pair["repetition_id"] == index and pair["status"] == "ok"
    timing, memory = pair["timing"], pair["memory"]
    for key in ("environment", "settings", "fixture", "retained_count"):
        assert timing[key] == memory[key], key
    for key in GL_KEYS:
        assert timing["environment"][key], key
        assert document["context"][key] == timing["environment"][key], key
    assert not timing["memory"]["enabled"]
    assert len(timing["timing"]["warm_frame_seconds"]) == 16
    checkpoints = memory["memory"]["checkpoints"]
    assert [point["name"] for point in checkpoints] == [
        "baseline",
        "loaded",
        "selected",
        "released",
        "context",
        "ready",
        "steady",
    ]


def seven_repetitions(executable, interleaving):
    result, document = invoke(executable, "0", interleaving)
    if result.returncode and "GPU unavailable:" in result.stdout:
        print(result.stdout, result.stderr)
        raise SystemExit(77)
    assert result.returncode == 0, (result.stdout, result.stderr)
    rows = [row for row in document["benchmarks"] if row["run_type"] == "iteration"]
    pairs = document["msc_owned_workloads"]["observations"]
    assert len(rows) == len(pairs) == 7
    for index, (row, pair) in enumerate(zip(rows, pairs, strict=True)):
        assert row["repetition_index"] == index
        assert row["iterations"] == 1
        assert row["run_name"] == "owned/star_replay/31/iterations:1/manual_time"
        assert not row.get("error_occurred", False)
        pair_identity(document, pair, index)
        timing = pair["timing"]["timing"]
        assert row["owned_selection_cpu_seconds"] == timing["selection_cpu_seconds"]
        assert row["owned_selection_wall_seconds"] == timing["selection_wall_seconds"]


def main():
    reject_warmup(sys.argv[1])
    for interleaving in ("false", "true"):
        seven_repetitions(sys.argv[1], interleaving)
    print("Tiny owned CLI scheduling/environment correctness checks passed")


if __name__ == "__main__":
    main()
