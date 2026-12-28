#!/usr/bin/env python3
"""Validate native CPU reports and retain reproducible, comparable CI history."""

import argparse
from datetime import datetime, timezone
import hashlib
import html
import json
import math
from pathlib import Path
import re
import statistics
import sys
from xml.sax.saxutils import escape


CASES = {
    "cpu/icrs_to_enu/1000000": (
        1_000_000,
        None,
        "Coordinate conversions/s (1M inputs)",
    ),
    "cpu/icrs_to_enu/4000000": (
        4_000_000,
        None,
        "Coordinate conversions/s (4M inputs)",
    ),
    "cpu/scintillation_frame/30": (
        256,
        1 / 30,
        "Shared frame preparations/s; exposure 1/30 s",
    ),
    "cpu/scintillation_frame/60": (
        256,
        1 / 60,
        "Shared frame preparations/s; exposure 1/60 s",
    ),
}
LEGACY_CASE_SET = "cpu-v1"
CASE_SETS = {
    LEGACY_CASE_SET: (
        "cpu/icrs_to_enu/1000000",
        "cpu/icrs_to_enu/4000000",
        "cpu/scintillation_frame/30",
        "cpu/scintillation_frame/60",
    ),
    "cpu-v2": (
        "cpu/icrs_to_enu/1000000",
        "cpu/scintillation_frame/30",
        "cpu/scintillation_frame/60",
    ),
}
BUILD_FIELDS = (
    "msc_compiler",
    "msc_build_type",
    "msc_support_compile_flags",
    "msc_core_compile_options",
    "msc_renderer_compile_options",
    "msc_cxx_standard",
    "msc_cxx_extensions",
    "msc_sanitizers",
    "msc_os",
    "msc_os_release",
    "msc_architecture",
    "library_version",
    "library_build_type",
)
HARDWARE_FIELDS = ("num_cpus", "mhz_per_cpu", "caches")
SCHEDULE_FIELDS = (
    "benchmark_min_time",
    "benchmark_min_warmup_time",
    "benchmark_enable_random_interleaving",
    "benchmark_dry_run",
    "benchmark_repetitions",
    "benchmark_time_unit",
    "benchmark_perf_counters",
)
UNITS = {"ns": 1e-9, "us": 1e-6, "ms": 1e-3, "s": 1.0}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def unique_object(pairs):
    result = {}
    for key, value in pairs:
        require(key not in result, f"Duplicate JSON key: {key}")
        result[key] = value
    return result


def invalid_constant(value):
    raise ValueError(f"Non-finite JSON value: {value}")


def finite_float(value):
    result = float(value)
    require(math.isfinite(result), "Non-finite JSON number")
    return result


def read_json(raw):
    return json.loads(
        raw,
        object_pairs_hook=unique_object,
        parse_constant=invalid_constant,
        parse_float=finite_float,
    )


def serialized(value):
    return json.dumps(value, sort_keys=True, indent=2, allow_nan=False) + "\n"


def digest(raw):
    return hashlib.sha256(raw).hexdigest()


def positive(value, name):
    require(type(value) in (float, int), f"{name} must be a number")
    require(math.isfinite(value) and value > 0, f"{name} must be finite and positive")
    return value


def integer(value, name, minimum=1):
    require(type(value) is int and value >= minimum, f"Invalid {name}")
    return value


def text_field(record, key, allow_empty=False):
    value = record.get(key)
    require(isinstance(value, str), f"Missing string: {key}")
    require(allow_empty or bool(value.strip()), f"Empty {key}")
    require(not value.startswith("unavailable"), f"Unavailable {key}")
    require(all(xml_character(c) for c in value), f"Invalid XML text: {key}")
    return value


def xml_character(character):
    code = ord(character)
    return (
        character in "\n\t\r"
        or 32 <= code <= 0xD7FF
        or 0xE000 <= code <= 0xFFFD
        or 0x10000 <= code <= 0x10FFFF
    )


def report_date(context):
    date = datetime.fromisoformat(text_field(context, "date").replace("Z", "+00:00"))
    require(date.tzinfo is not None, "Report date needs an explicit timezone")
    return date.astimezone(timezone.utc).isoformat().replace("+00:00", "Z")


def validate_context(context, revision):
    require(isinstance(context, dict), "Missing native context")
    require(
        context.get("msc_git_revision") == revision,
        "Report revision differs from CI revision",
    )
    require(context.get("msc_git_dirty") == "false", "Dirty build is not a CI baseline")
    require(context.get("msc_build_type") == "Release", "History requires Release")
    require(context.get("msc_sanitizers") == "OFF", "History requires sanitizers OFF")
    require(
        context.get("library_build_type") == "release",
        "Benchmark library must be release",
    )
    for key in ("msc_source_inputs_sha256", "msc_build_inputs_sha256"):
        require(
            re.fullmatch(r"[0-9a-f]{64}", text_field(context, key)), f"Invalid {key}"
        )
    for key in BUILD_FIELDS:
        text_field(context, key, allow_empty=key.endswith(("_flags", "_options")))
    for key in ("msc_cpu_model", "msc_fixture", "msc_fixture_seed_decimal"):
        text_field(context, key)
    for key in SCHEDULE_FIELDS:
        text_field(context, f"msc_{key}_input", allow_empty=True)
    require(
        context["msc_benchmark_dry_run_input"] == "false",
        "Dry runs cannot be published",
    )
    for key in HARDWARE_FIELDS:
        require(key in context, f"Missing hardware identity: {key}")
    integer(context["num_cpus"], "num_cpus")
    positive(context["mhz_per_cpu"], "mhz_per_cpu")
    require(isinstance(context["caches"], list), "Invalid caches")
    return report_date(context)


def workload(row, case):
    operations, exposure, _ = CASES[case]
    require(row.get("operations_per_batch") == operations, f"Wrong workload: {case}")
    require(row.get("threads") == 1, "History supports single-thread CPU cases")
    if exposure is not None:
        actual = positive(row.get("exposure_seconds"), "exposure_seconds")
        require(math.isclose(actual, exposure, rel_tol=1e-12), "Wrong exposure")
    return {
        "case": case,
        "operations_per_batch": operations,
        "exposure_seconds": exposure,
        "threads": 1,
        "label": text_field(row, "label"),
    }


def repetition_rates(row, operations):
    iterations = integer(row.get("iterations"), "iterations")
    require(row.get("raw_iterations") == iterations, "Inconsistent raw_iterations")
    require(
        row.get("raw_operations") == iterations * operations,
        "Inconsistent raw_operations",
    )
    factor = UNITS.get(row.get("time_unit"))
    require(factor is not None, "Unknown native time unit")
    result = {}
    for signal, native in (("cpu", "cpu_time"), ("elapsed", "real_time")):
        seconds = positive(
            row.get(f"{signal}_seconds_per_operation"), f"{signal} seconds/op"
        )
        batch = positive(row.get(native), native) * factor / operations
        require(
            math.isclose(seconds, batch, rel_tol=1e-9), f"Inconsistent {signal} units"
        )
        result[signal] = positive(1 / seconds, f"{signal} rate")
    return result


def collect_rows(rows, repetitions, cases):
    require(isinstance(rows, list) and bool(rows), "No benchmark rows")
    groups = {case: [] for case in cases}
    for row in rows:
        require(isinstance(row, dict), "Invalid benchmark row")
        require(
            not any(row.get(k) for k in ("error_occurred", "skipped", "error_message")),
            "Failed/skipped benchmark row",
        )
        kind = row.get("run_type")
        require(kind in ("iteration", "aggregate"), "Unknown run_type")
        case = row.get("run_name", row.get("name"))
        require(isinstance(case, str) and case in groups, f"Unexpected case: {case}")
        if kind == "aggregate":
            continue
        require(row.get("repetitions") == repetitions, "Unexpected repetition count")
        index = integer(row.get("repetition_index"), "repetition_index", minimum=0)
        work = workload(row, case)
        rates = repetition_rates(row, work["operations_per_batch"])
        groups[case].append((index, work, rates))
    return groups


def rate_summary(rates):
    mean = statistics.mean(rates)
    return {
        "median": statistics.median(rates),
        "min": min(rates),
        "max": max(rates),
        "cv_percent": statistics.stdev(rates) / mean * 100 if len(rates) > 1 else None,
    }


def summarize_rows(rows, repetitions, cases):
    summaries = []
    for case, samples in collect_rows(rows, repetitions, cases).items():
        samples.sort(key=lambda sample: sample[0])
        require(
            [s[0] for s in samples] == list(range(repetitions)),
            f"Incomplete/duplicate repetitions: {case}",
        )
        work = samples[0][1]
        require(all(s[1] == work for s in samples), f"Workload changed within {case}")
        summaries.append(
            {
                "workload": work,
                "repetitions": repetitions,
                "cpu": rate_summary([s[2]["cpu"] for s in samples]),
                "elapsed": rate_summary([s[2]["elapsed"] for s in samples]),
            }
        )
    return summaries


def cohort_context(context, metadata):
    keys = set(BUILD_FIELDS + HARDWARE_FIELDS)
    keys.update(f"msc_{key}_input" for key in SCHEDULE_FIELDS)
    keys.update(key for key in context if key.startswith(("msc_fixture", "msc_cpu_")))
    keys.update(
        key
        for key in ("cpu_scaling_enabled", "aslr_enabled", "msc_replay")
        if key in context
    )
    result = {key: context[key] for key in sorted(keys)}
    result.update(
        {key: metadata[key] for key in ("runner_label", "runner_image", "repository")}
    )
    return result


def validate_metadata(metadata):
    require(
        isinstance(metadata, dict) and metadata.get("schema_version") == 1,
        "Unknown metadata schema",
    )
    require(
        re.fullmatch(r"[0-9a-f]{40}", text_field(metadata, "revision")),
        "Invalid revision",
    )
    require(
        re.fullmatch(
            r"[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+", text_field(metadata, "repository")
        ),
        "Invalid repository",
    )
    for key in ("run_id", "run_attempt", "repetitions"):
        integer(metadata.get(key), key)
    for key in ("runner_label", "runner_image"):
        text_field(metadata, key)
    case_set = metadata.get("case_set", LEGACY_CASE_SET)
    require(
        isinstance(case_set, str) and case_set in CASE_SETS,
        "Unknown CPU case set",
    )
    return CASE_SETS[case_set]


def record_name(metadata):
    return f"{metadata['revision']}-{metadata['run_id']}-{metadata['run_attempt']}"


def observation(raw, metadata):
    cases = validate_metadata(metadata)
    require(metadata.get("sha256") == digest(raw), "Native report checksum mismatch")
    report = read_json(raw)
    require(isinstance(report, dict), "Expected native report object")
    context = report.get("context")
    date = validate_context(context, metadata["revision"])
    require(metadata.get("date") == date, "Metadata/report date mismatch")
    cohort = cohort_context(context, metadata)
    summaries = summarize_rows(report.get("benchmarks"), metadata["repetitions"], cases)
    for summary in summaries:
        identity = {"context": cohort, "workload": summary["workload"]}
        summary["cohort"] = digest(serialized(identity).encode())
    return {
        **metadata,
        "file": f"data/{record_name(metadata)}.json",
        "cohort_context": cohort,
        "cases": summaries,
        "source_inputs_sha256": context["msc_source_inputs_sha256"],
        "build_inputs_sha256": context["msc_build_inputs_sha256"],
    }


def load_history(root):
    observations = []
    data = root / "data"
    raw_files = {
        p.name for p in data.glob("*.json") if not p.name.endswith(".meta.json")
    }
    metadata_files = list(data.glob("*.meta.json"))
    require(len(raw_files) == len(metadata_files), "Orphan report or metadata in data/")
    for path in sorted(metadata_files):
        require(not path.is_symlink(), "Symlink metadata is not supported")
        metadata = read_json(path.read_bytes())
        validate_metadata(metadata)
        name = record_name(metadata)
        require(path.name == name + ".meta.json", "Metadata filename mismatch")
        raw_path = data / (name + ".json")
        require(
            raw_path.name in raw_files and not raw_path.is_symlink(),
            "Missing/linked raw report",
        )
        observations.append(observation(raw_path.read_bytes(), metadata))
    return sorted(
        observations,
        key=lambda item: (
            item["date"],
            item["run_id"],
            item["run_attempt"],
            item["revision"],
        ),
    )


def immutable_write(path, raw):
    if path.exists():
        require(
            path.read_bytes() == raw,
            f"Refusing to overwrite retained report: {path.name}",
        )
    else:
        path.write_bytes(raw)


def add_report(root, report_path, metadata):
    raw = report_path.read_bytes()
    report = read_json(raw)
    require(isinstance(report, dict), "Expected native report object")
    metadata = {**metadata, "schema_version": 1, "sha256": digest(raw)}
    metadata["date"] = validate_context(report.get("context"), metadata["revision"])
    observation(raw, metadata)
    load_history(root)  # Reject corrupt retained history before writing anything.
    data = root / "data"
    data.mkdir(parents=True, exist_ok=True)
    name = record_name(metadata)
    paths = [
        (data / (name + ".json"), raw),
        (data / (name + ".meta.json"), serialized(metadata).encode()),
    ]
    for path, content in paths:
        require(not path.is_symlink(), "Symlink output is not supported")
        require(
            not path.exists() or path.read_bytes() == content,
            f"Conflicting run: {name}",
        )
    for path, content in paths:
        immutable_write(path, content)
    render(root)


def markdown(value):
    value = html.escape(str(value), quote=True)
    for char in "\\`*[]_|":
        value = value.replace(char, f"&#{ord(char)};")
    return value.replace("\r", "")


def run_url(item):
    return f"https://github.com/{item['repository']}/actions/runs/{item['run_id']}/attempts/{item['run_attempt']}"


def format_rate(summary):
    cv = summary["cv_percent"]
    variation = "CV unavailable" if cv is None else f"CV {cv:.2f}%"
    return f"{summary['median']:,.3f} ({variation})"


def table_rows(item):
    revision = item["revision"]
    commit = f"https://github.com/{item['repository']}/commit/{revision}"
    identity = f"[{revision[:12]}]({commit}) / [{item['run_id']}.{item['run_attempt']}]({run_url(item)})"
    result = []
    for summary in item["cases"]:
        case = summary["workload"]["case"]
        result.append(
            f"| {item['date']} | {identity} | {case} | {summary['cohort'][:12]} | "
            f"{format_rate(summary['cpu'])} | {format_rate(summary['elapsed'])} | "
            f"{summary['repetitions']} | [JSON]({item['file']}) |"
        )
    return result


def markdown_index(items):
    lines = [
        "# CPU benchmark history",
        "",
        "![CPU throughput history](history.svg)",
        "",
        "Rates are operations/s: coordinate conversions or shared frame preparations, never stars for scintillation.",
        "Medians and sample CVs are computed from inverse per-operation repetition times; whiskers show min/max.",
        "Hosted runners are noisy; matching cohorts do not establish identical load or an improvement. See [policy](README.md).",
        "",
        "| UTC date | Commit / run.attempt | Workload | Cohort | CPU rate (CV) | Elapsed rate (CV) | Repetitions | Native report |",
        "| --- | --- | --- | --- | --- | --- | --- | --- |",
    ]
    for item in items:
        lines.extend(table_rows(item))
    lines.extend(["", "## Cohort identities", ""])
    cohorts = {
        summary["cohort"]: {
            "context": item["cohort_context"],
            "workload": summary["workload"],
        }
        for item in items
        for summary in item["cases"]
    }
    for cohort, identity in sorted(cohorts.items()):
        lines.extend(
            [
                f"### {cohort[:12]}",
                "",
                f"<pre>{markdown(serialized(identity))}</pre>",
                "",
            ]
        )
    return "\n".join(lines) + "\n"


def svg_text(x, y, value, size=13):
    return f'<text x="{x}" y="{y}" font-size="{size}">{escape(str(value))}</text>'


def graph_title(item, summary):
    return (
        f"{item['date']} commit {item['revision']} run {item['run_id']}.{item['run_attempt']}; "
        f"{summary['workload']['case']}; CPU {item['cohort_context']['msc_cpu_model']}; "
        f"image {item['runner_image']}; cohort {summary['cohort'][:12]}; "
        f"median {format_rate(summary['cpu'])}; min {summary['cpu']['min']:.3f}; "
        f"max {summary['cpu']['max']:.3f}; repetitions {summary['repetitions']}"
    )


def cohort_colors(items):
    contexts = sorted({serialized(item["cohort_context"]) for item in items})
    return {
        context: f"hsl({i * 137.508 % 360:.3f},65%,36%)"
        for i, context in enumerate(contexts)
    }


def draw_points(points, observation_count, left, top, width, height, maximum, colors):
    result, previous = [], {}
    for i, item, summary in points:
        x = left + (i + 0.5) * width / observation_count
        rate = summary["cpu"]
        y = top + height * (1 - rate["median"] / maximum)
        high, low = (top + height * (1 - rate[k] / maximum) for k in ("max", "min"))
        cohort = summary["cohort"]
        color = colors[serialized(item["cohort_context"])]
        if cohort in previous:
            px, py = previous[cohort]
            result.append(
                f'<path d="M {px:.2f} {py:.2f} L {x:.2f} {y:.2f}" stroke="{color}" fill="none"/>'
            )
        previous[cohort] = x, y
        result.append(
            f'<g stroke="{color}" fill="{color}"><title>{escape(graph_title(item, summary))}</title>'
        )
        result.append(
            f'<path d="M {x:.2f} {high:.2f} V {low:.2f} M {x - 4:.2f} {high:.2f} h 8 M {x - 4:.2f} {low:.2f} h 8"/><circle cx="{x:.2f}" cy="{y:.2f}" r="4"/></g>'
        )
        result.append(svg_text(x - 15, top + height + 20, i + 1, 11))
    return result


def graph_panel(items, case, position, width, colors):
    top, height, left = 125 + position * 310, 210, 100
    points = [
        (i, item, summary)
        for i, item in enumerate(items)
        for summary in item["cases"]
        if summary["workload"]["case"] == case
    ]
    maximum = max(s["cpu"]["max"] for _, _, s in points) * 1.1
    result = [svg_text(left, top - 18, CASES[case][2], 17)]
    for tick in range(5):
        y = top + height * tick / 4
        value = maximum * (1 - tick / 4)
        result.extend(
            [
                f'<path d="M {left} {y:.2f} H {left + width}" stroke="#dde3eb"/>',
                svg_text(8, y + 4, f"{value:,.0f}", 11),
            ]
        )
    result.extend(
        draw_points(points, len(items), left, top, width, height, maximum, colors)
    )
    result.append(
        svg_text(
            left,
            top + height + 40,
            "Observation number (UTC order); lines connect matching cohorts only",
            12,
        )
    )
    return result


def svg_history(items):
    width = max(800, len(items) * 45)
    observed_cases = {
        summary["workload"]["case"] for item in items for summary in item["cases"]
    }
    cases = [case for case in CASES if case in observed_cases]
    legend_top = 150 + len(cases) * 310
    height = legend_top + 10 + len(items) * 22
    colors = cohort_colors(items)
    result = [
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{width + 130}" height="{height}" viewBox="0 0 {width + 130} {height}" role="img">',
        "<title>CPU benchmark throughput history</title>",
        "<desc>Independent workload panels, CPU-time rates, median and repetition min/max. Cohort details and elapsed rates are in index.md and index.json.</desc>",
        '<rect width="100%" height="100%" fill="white"/>',
        '<g font-family="sans-serif" fill="#182435">',
        svg_text(25, 30, "CPU throughput across versions", 23),
        svg_text(
            25,
            54,
            "CPU-time rates; median with repetition min/max. Colours/lines identify matching cohorts.",
        ),
        svg_text(
            25,
            76,
            "Shared hosted hardware is noisy. No regression gate or automatic better/worse verdict.",
        ),
    ]
    for i, case in enumerate(cases):
        result.extend(graph_panel(items, case, i, width, colors))
    for i, item in enumerate(items):
        label = f"{i + 1}: {item['date']} | {item['revision'][:12]} | run {item['run_id']}.{item['run_attempt']} | {item['cohort_context']['msc_cpu_model']}"
        color = colors[serialized(item["cohort_context"])]
        y = legend_top + i * 22
        result.append(f'<circle cx="14" cy="{y - 4}" r="4" fill="{color}"/>')
        result.append(svg_text(25, y, label, 12))
    return "\n".join(result + ["</g></svg>", ""])


def render(root):
    items = load_history(root)
    require(bool(items), "No retained observations; no empty placeholder is generated")
    (root / "index.json").write_text(
        serialized({"schema_version": 1, "observations": items}), encoding="utf-8"
    )
    (root / "index.md").write_text(markdown_index(items), encoding="utf-8")
    (root / "history.svg").write_text(svg_history(items), encoding="utf-8")
    update_readme(root)


def update_readme(root):
    path = root / "README.md"
    if not path.exists():
        return
    begin, end = "<!-- cpu-history:start -->", "<!-- cpu-history:end -->"
    content = path.read_text(encoding="utf-8")
    require(
        content.count(begin) == content.count(end) == 1,
        "Missing/duplicate README history markers",
    )
    start, stop = content.index(begin) + len(begin), content.index(end)
    require(start < stop, "Reversed README history markers")
    generated = (
        "\n\n![CPU throughput history](history.svg)\n\n"
        "[Version table and cohort identities](index.md) · [Machine-readable index](index.json)\n\n"
    )
    path.write_text(content[:start] + generated + content[stop:], encoding="utf-8")


def arguments():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path("docs/benchmarks"))
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser(
        "render", help="Rebuild SVG and indexes from retained native reports"
    )
    add = commands.add_parser(
        "add", help="Validate and retain one successful trusted CPU run"
    )
    add.add_argument("report", type=Path)
    for name in ("revision", "repository", "runner-label", "runner-image"):
        add.add_argument(f"--{name}", required=True)
    for name in ("run-id", "run-attempt"):
        add.add_argument(f"--{name}", required=True, type=int)
    add.add_argument(
        "--case-set",
        choices=CASE_SETS,
        default=argparse.SUPPRESS,
        help="Expected CPU cases (omitted for legacy cpu-v1 reports)",
    )
    add.add_argument("--repetitions", type=int, default=5)
    return parser.parse_args()


def main():
    args = arguments()
    try:
        if args.command == "render":
            render(args.root)
        else:
            metadata = {
                key: value
                for key, value in vars(args).items()
                if key not in ("command", "root", "report")
            }
            add_report(args.root, args.report, metadata)
    except (ValueError, OSError, TypeError, KeyError, OverflowError) as error:
        print(f"benchmark history: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
