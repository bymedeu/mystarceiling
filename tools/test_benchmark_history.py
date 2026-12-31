"""Synthetic CPU history fixtures; never import local performance observations."""

import copy
import importlib.util
import json
import os
from pathlib import Path
import shlex
import shutil
import statistics
import subprocess
import sys
import tempfile
import textwrap
import unittest
import xml.etree.ElementTree as ET


SPEC = importlib.util.spec_from_file_location(
    "benchmark_history", Path(__file__).with_name("benchmark_history.py")
)
history = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(history)
REVISION = "a" * 40
CURRENT_CASES = (
    "cpu/icrs_to_enu/1000000",
    "cpu/scintillation_frame/30",
    "cpu/scintillation_frame/60",
)
LEGACY_4M_CASE = "cpu/icrs_to_enu/4000000"


def native_context(revision=REVISION):
    context = {key: "synthetic" for key in history.BUILD_FIELDS}
    context.update({f"msc_{key}_input": "" for key in history.SCHEDULE_FIELDS})
    context.update(
        {
            "date": "2026-01-02T03:04:05+00:00",
            "msc_git_revision": revision,
            "msc_git_dirty": "false",
            "msc_build_type": "Release",
            "msc_sanitizers": "OFF",
            "library_build_type": "release",
            "msc_cpu_model": "Synthetic CPU",
            "msc_fixture": "synthetic-fixture-v1",
            "msc_fixture_seed_decimal": "123",
            "msc_source_inputs_sha256": "1" * 64,
            "msc_build_inputs_sha256": "2" * 64,
            "msc_benchmark_dry_run_input": "false",
            "num_cpus": 2,
            "mhz_per_cpu": 2000,
            "caches": [],
            "load_avg": [0.1],
        }
    )
    return context


def iteration(case, index, seconds, repetitions=3, unit="ns"):
    operations, exposure, _ = history.CASES[case]
    iterations = [7, 1, 100][index % 3]
    row = {
        "name": case,
        "run_name": case,
        "run_type": "iteration",
        "repetition_index": index,
        "repetitions": repetitions,
        "threads": 1,
        "iterations": iterations,
        "raw_iterations": iterations,
        "raw_operations": iterations * operations,
        "operations_per_batch": operations,
        "cpu_seconds_per_operation": seconds,
        "elapsed_seconds_per_operation": seconds * 2,
        "cpu_time": seconds * operations / history.UNITS[unit],
        "real_time": seconds * 2 * operations / history.UNITS[unit],
        "time_unit": unit,
        "label": "Synthetic workload; never real evidence",
    }
    if exposure is not None:
        row["exposure_seconds"] = exposure
    return row


def native_report(revision=REVISION, seconds=(1e-8, 2e-8, 1e-7), cases=history.CASES):
    context = native_context(revision)
    context["msc_benchmark_repetitions_input"] = str(len(seconds))
    return {
        "context": context,
        "benchmarks": [
            iteration(case, i, value, len(seconds))
            for case in cases
            for i, value in enumerate(seconds)
        ],
    }


def metadata(revision=REVISION, run_id=101, attempt=1, repetitions=3):
    return {
        "revision": revision,
        "repository": "synthetic/repository",
        "run_id": run_id,
        "run_attempt": attempt,
        "runner_label": "synthetic hosted runner",
        "runner_image": "synthetic image version 1",
        "repetitions": repetitions,
    }


class BenchmarkHistoryTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="msc-history-test-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name) / "history"
        self.report_path = Path(temporary.name) / "native.json"
        self.report = native_report()
        self.metadata = metadata()

    def add(self, report=None, meta=None):
        self.report_path.write_text(json.dumps(report or self.report), encoding="utf-8")
        raw = self.report_path.read_bytes()
        history.add_report(self.root, self.report_path, meta or self.metadata)
        return raw

    def rejected(self, report=None, meta=None):
        with self.assertRaises((ValueError, TypeError)):
            self.add(report, meta)
        self.assertFalse(
            self.root.exists(), "Rejected input must not create retained history"
        )

    def snapshot(self):
        return {
            p.relative_to(self.root): p.read_bytes()
            for p in self.root.rglob("*")
            if p.is_file()
        }

    def summaries(self):
        return history.load_history(self.root)[0]["cases"]

    def test_inverse_rates_use_repetitions_not_inverse_median_or_weighted_batches(self):
        self.report = native_report(seconds=(1e-8, 1e-7))
        self.metadata["repetitions"] = 2
        self.add()
        rates = [1e8, 1e7]
        actual = self.summaries()[0]["cpu"]
        self.assertEqual(actual["median"], statistics.median(rates))
        self.assertNotEqual(actual["median"], 1 / statistics.median([1e-8, 1e-7]))
        self.assertAlmostEqual(
            actual["cv_percent"], 100 * statistics.stdev(rates) / statistics.mean(rates)
        )
        self.assertEqual(self.summaries()[0]["elapsed"]["median"], actual["median"] / 2)

    def test_native_aggregate_rows_are_retained_but_never_measured_samples(self):
        aggregate = copy.deepcopy(self.report["benchmarks"][0])
        aggregate.update(
            run_type="aggregate",
            name=aggregate["name"] + "_median",
            aggregate_name="median",
            cpu_seconds_per_operation=9999,
        )
        self.report["benchmarks"].append(aggregate)
        raw = self.add()
        retained = self.root / "data" / f"{REVISION}-101-1.json"
        self.assertEqual(retained.read_bytes(), raw)
        self.assertEqual(self.summaries()[0]["cpu"]["median"], 5e7)
        self.assertEqual(self.summaries()[0]["repetitions"], 3)

    def test_native_display_units_do_not_change_operation_rate(self):
        for unit in history.UNITS:
            with self.subTest(unit=unit):
                row = iteration(next(iter(history.CASES)), 0, 2e-8, unit=unit)
                self.assertEqual(
                    history.repetition_rates(row, 1_000_000),
                    {"cpu": 5e7, "elapsed": 2.5e7},
                )

    def test_single_repetition_variation_is_unavailable(self):
        self.report = native_report(seconds=(1e-8,))
        self.metadata["repetitions"] = 1
        self.add()
        self.assertIsNone(self.summaries()[0]["cpu"]["cv_percent"])
        self.assertIn("CV unavailable", (self.root / "index.md").read_text())

    def test_missing_case_or_repetition_and_duplicate_indices_are_rejected(self):
        for mode in ("case", "repetition", "duplicate", "count"):
            report = native_report()
            rows = report["benchmarks"]
            if mode == "case":
                del rows[:3]
            elif mode == "repetition":
                del rows[0]
            elif mode == "duplicate":
                rows[1]["repetition_index"] = 0
            else:
                rows[0]["repetitions"] = 4
            with self.subTest(mode=mode):
                self.rejected(report)

    def test_case_set_version_rejects_missing_and_mixed_rows(self):
        current = native_report(cases=CURRENT_CASES)
        current_meta = dict(self.metadata, case_set="cpu-v2")
        self.rejected(current)  # Legacy metadata still requires the 4M case.
        self.rejected(self.report, current_meta)
        self.rejected(current, dict(self.metadata, case_set="cpu-v3"))

        for mode in (
            "missing case",
            "missing repetition",
            "legacy row",
            "legacy aggregate",
        ):
            report = copy.deepcopy(current)
            rows = report["benchmarks"]
            if mode == "missing case":
                del rows[:3]
            elif mode == "missing repetition":
                del rows[0]
            else:
                row = iteration(LEGACY_4M_CASE, 0, 1e-8)
                if mode == "legacy aggregate":
                    row["run_type"] = "aggregate"
                rows.append(row)
            with self.subTest(mode=mode):
                self.rejected(report, current_meta)

    def test_failed_or_skipped_rows_cannot_be_published_as_partial_baselines(self):
        for key in ("error_occurred", "skipped", "error_message"):
            for kind in ("iteration", "aggregate"):
                report = native_report()
                report["benchmarks"][0].update({key: True, "run_type": kind})
                with self.subTest(key=key, kind=kind):
                    self.rejected(report)

    def test_invalid_operation_samples_are_rejected(self):
        changes = {
            "cpu_seconds_per_operation": [
                0,
                -1,
                None,
                True,
                float("nan"),
                float("inf"),
                1e-320,
            ],
            "elapsed_seconds_per_operation": [0, "bad"],
            "time_unit": ["minutes", None],
            "cpu_time": [0, 5],
            "iterations": [0, True],
            "raw_iterations": [999],
            "raw_operations": [123],
            "operations_per_batch": [10],
            "threads": [2],
        }
        for key, values in changes.items():
            for value in values:
                report = native_report()
                report["benchmarks"][0][key] = value
                with self.subTest(key=key, value=value):
                    self.rejected(report)

    def test_inconsistent_exposure_or_workload_labels_are_rejected(self):
        self.report["benchmarks"][-1]["exposure_seconds"] = 0.1
        self.rejected()
        self.report = native_report()
        self.report["benchmarks"][1]["label"] = "Changed workload"
        self.rejected()

    def test_gpu_unknown_cases_and_unknown_row_types_are_rejected(self):
        for name in ("gpu/production_render/1000000", "cpu/future_case"):
            report = native_report()
            report["benchmarks"][0]["run_name"] = name
            self.rejected(report)
        self.report["benchmarks"][0]["run_type"] = "unknown"
        self.rejected()

    def test_invalid_build_or_provenance_is_rejected(self):
        changes = {
            "msc_git_revision": "b" * 40,
            "msc_git_dirty": "true",
            "msc_build_type": "Debug",
            "msc_sanitizers": "ON",
            "library_build_type": "debug",
            "msc_cpu_model": "unavailable: not found",
            "msc_compiler": "",
            "msc_fixture": "",
            "msc_benchmark_dry_run_input": "true",
            "msc_source_inputs_sha256": "unknown",
            "date": "2026-01-02T03:04:05",
            "num_cpus": 0,
        }
        for key, value in changes.items():
            report = native_report()
            report["context"][key] = value
            with self.subTest(key=key):
                self.rejected(report)

    def test_missing_required_identity_is_rejected(self):
        for key in (
            "msc_compiler",
            "msc_fixture_seed_decimal",
            "msc_cpu_model",
            "caches",
        ):
            report = native_report()
            del report["context"][key]
            with self.subTest(key=key):
                self.rejected(report)

    def test_missing_index_and_xml_invalid_identity_are_rejected(self):
        del self.report["benchmarks"][0]["repetition_index"]
        self.rejected()
        for character in ("\x01", "\ud800", "\uffff"):
            report = native_report()
            report["context"]["msc_cpu_model"] = "Invalid " + character
            self.rejected(report)

    def test_revision_and_source_fingerprints_do_not_break_comparable_cohorts(self):
        self.add()
        original = [s["cohort"] for s in self.summaries()]
        second = native_report("b" * 40)
        second["context"].update(
            msc_source_inputs_sha256="3" * 64,
            msc_build_inputs_sha256="4" * 64,
            host_name="another",
            load_avg=[9],
        )
        self.add(second, metadata("b" * 40, 102))
        latest = history.load_history(self.root)[-1]
        self.assertEqual(original, [s["cohort"] for s in latest["cases"]])
        self.assertEqual(len(set(original)), 4, "Each workload needs its own cohort")

    def test_hardware_build_fixture_and_scheduling_changes_split_cohorts(self):
        self.add()
        first = self.summaries()[0]["cohort"]
        changes = {
            "msc_cpu_model": "Other CPU",
            "mhz_per_cpu": 2100,
            "num_cpus": 4,
            "msc_compiler": "Other compiler",
            "msc_support_compile_flags": "-O2",
            "msc_fixture": "fixture-v2",
            "msc_fixture_seed_decimal": "456",
            "msc_os_release": "another kernel",
            "msc_benchmark_min_time_input": "1s",
        }
        for offset, (key, value) in enumerate(changes.items(), start=1):
            report = native_report()
            report["context"][key] = value
            self.add(report, metadata(run_id=101 + offset))
            latest = history.load_history(self.root)[-1]
            self.assertNotEqual(first, latest["cases"][0]["cohort"], key)

    def test_runner_image_changes_split_cohorts(self):
        self.add()
        first = self.summaries()[0]["cohort"]
        meta = metadata(run_id=102)
        meta["runner_image"] = "new image"
        self.add(meta=meta)
        self.assertNotEqual(
            first, history.load_history(self.root)[-1]["cases"][0]["cohort"]
        )

    def test_raw_history_retention_idempotency_and_attempt_identity(self):
        raw = self.add()
        original = self.snapshot()
        self.add()
        self.assertEqual(self.snapshot(), original)
        self.add(meta=metadata(attempt=2))
        self.add(native_report("b" * 40), metadata("b" * 40, 102))
        self.assertEqual(len(history.load_history(self.root)), 3)
        retained = self.root / "data" / f"{REVISION}-101-1.json"
        self.assertEqual(retained.read_bytes(), raw)
        before = self.snapshot()
        history.render(self.root)
        self.assertEqual(self.snapshot(), before)

    def test_conflicting_run_never_overwrites_or_mutates_history(self):
        self.add()
        before = self.snapshot()
        changed = native_report(seconds=(2e-8, 3e-8, 4e-8))
        with self.assertRaisesRegex(ValueError, "Conflicting run"):
            self.add(changed)
        self.assertEqual(self.snapshot(), before)

    def test_corrupt_checksums_and_orphan_records_fail_closed(self):
        self.add()
        raw_path = self.root / "data" / f"{REVISION}-101-1.json"
        raw_path.write_text("{}")
        with self.assertRaisesRegex(ValueError, "checksum"):
            history.render(self.root)
        raw_path.unlink()
        with self.assertRaisesRegex(ValueError, "Orphan"):
            history.render(self.root)

    def test_symlink_output_is_rejected(self):
        data = self.root / "data"
        data.mkdir(parents=True)
        target = self.root / "untouched"
        target.write_text("untouched")
        (data / f"{REVISION}-101-1.json").symlink_to(target)
        with self.assertRaises(ValueError):
            self.add()
        self.assertEqual(target.read_text(), "untouched")

    def test_svg_is_xml_escaped_and_index_prevents_markdown_html_injection(self):
        attack = '</text><script>alert("x")</script> & | [link](x) ` *'
        self.report["context"]["msc_cpu_model"] = attack
        for row in self.report["benchmarks"]:
            row["label"] = attack
        self.add()
        svg = (self.root / "history.svg").read_text()
        ET.fromstring(svg)
        self.assertNotIn("<script>", svg)
        self.assertIn("&lt;script&gt;", svg)
        index = (self.root / "index.md").read_text()
        self.assertNotIn("<script>", index)
        self.assertNotIn("[link](x)", index)
        self.assertIn("&#124;", index)

    def test_svg_panels_have_distinct_units_and_no_cross_cohort_lines(self):
        self.add()
        svg = (self.root / "history.svg").read_text()
        self.assertIn("Coordinate conversions/s (1M inputs)", svg)
        self.assertIn("Coordinate conversions/s (4M inputs)", svg)
        self.assertIn("exposure 1/30 s", svg)
        self.assertIn("exposure 1/60 s", svg)
        different = native_report("b" * 40)
        different["context"]["msc_cpu_model"] = "Other CPU"
        self.add(different, metadata("b" * 40, 102))
        xml = ET.fromstring((self.root / "history.svg").read_text())
        lines = [
            p
            for p in xml.iter("{http://www.w3.org/2000/svg}path")
            if p.get("fill") == "none"
        ]
        self.assertFalse(lines)
        self.add(meta=metadata(run_id=103))
        xml = ET.fromstring((self.root / "history.svg").read_text())
        lines = [
            p
            for p in xml.iter("{http://www.w3.org/2000/svg}path")
            if p.get("fill") == "none"
        ]
        self.assertEqual(len(lines), 4)

    def test_current_history_renders_4m_only_for_retained_legacy_runs(self):
        current_meta = dict(self.metadata, case_set="cpu-v2", repetitions=7)
        self.add(native_report(seconds=(1e-8,) * 7, cases=CURRENT_CASES), current_meta)
        self.assertEqual(
            [s["workload"]["case"] for s in self.summaries()], list(CURRENT_CASES)
        )
        self.assertNotIn(
            "Coordinate conversions/s (4M inputs)",
            (self.root / "history.svg").read_text(),
        )

        legacy_metadata = metadata(run_id=102, repetitions=5)
        legacy_raw = self.add(native_report(seconds=(2e-8,) * 5), legacy_metadata)
        retained = self.root / "data" / f"{REVISION}-102-1.json"
        retained_meta = retained.with_suffix(".meta.json")
        legacy_meta = retained_meta.read_bytes()
        self.assertNotIn("case_set", json.loads(legacy_meta))
        self.add(
            native_report(seconds=(1e-8,) * 7, cases=CURRENT_CASES),
            dict(current_meta, run_id=103),
        )
        history.render(self.root)
        self.assertEqual(retained.read_bytes(), legacy_raw)
        self.assertEqual(retained_meta.read_bytes(), legacy_meta)

        svg = (self.root / "history.svg").read_text()
        self.assertIn("Coordinate conversions/s (4M inputs)", svg)
        titles = ET.fromstring(svg).iter("{http://www.w3.org/2000/svg}title")
        legacy_points = [t.text for t in titles if LEGACY_4M_CASE in t.text]
        self.assertEqual(len(legacy_points), 1)
        self.assertIn("run 102.1", legacy_points[0])

    def test_strict_json_and_malformed_documents_fail_without_a_placeholder(self):
        for raw in ('{"a":1,"a":2}', '{"x":NaN}', '{"x":1e999}', "[1]", "{", "{}"):
            self.report_path.write_text(raw)
            with self.subTest(raw=raw), self.assertRaises(ValueError):
                history.add_report(self.root, self.report_path, self.metadata)
            self.assertFalse(self.root.exists())

    def test_metadata_cannot_escape_data_directory_or_spoof_run_identity(self):
        for key, value in (
            ("revision", "../bad"),
            ("repository", "owner/repo?x"),
            ("run_id", 0),
            ("run_attempt", True),
            ("runner_image", ""),
        ):
            meta = metadata()
            meta[key] = value
            with self.subTest(key=key):
                self.rejected(meta=meta)

    def test_cli_reports_errors_and_regenerates_retained_history(self):
        script = str(Path(history.__file__))
        command = [sys.executable, script, "--root", str(self.root), "render"]
        invalid = subprocess.run(command, capture_output=True, text=True, check=False)
        self.assertEqual(invalid.returncode, 1)
        self.assertIn("No retained observations", invalid.stderr)
        self.add()
        before = self.snapshot()
        subprocess.run(command, capture_output=True, text=True, check=True)
        self.assertEqual(before, self.snapshot())

    def test_hosted_workflow_requests_one_coordinate_case_and_seven_repetitions(self):
        source = Path(__file__).resolve().parents[1]
        workflow = (source / ".github/workflows/benchmarks.yml").read_text()
        benchmark = next(
            line
            for line in workflow.splitlines()
            if line.strip().startswith("bin/release/msc_bench ")
        )
        options = shlex.split(benchmark)
        self.assertIn("--benchmark_counts=1000000", options)
        self.assertIn(
            "--benchmark_filter=^cpu/(icrs_to_enu|scintillation_frame)/", options
        )
        self.assertIn("--benchmark_repetitions=7", options)

    def test_hosted_workflow_accepts_three_cases_with_seven_repetitions(self):
        source = Path(__file__).resolve().parents[1]
        workflow = (source / ".github/workflows/benchmarks.yml").read_text()
        step = workflow.split(
            "name: Validate repetitions and generate CPU history preview", 1
        )[1]
        script = textwrap.dedent(
            step.split("        run: |\n", 1)[1].split("      - name:", 1)[0]
        )
        workspace = self.root.parent
        (workspace / "docs/benchmarks").mkdir(parents=True)
        (workspace / "tools").mkdir()
        shutil.copy(history.__file__, workspace / "tools")
        report_path = workspace / "benchmark-results/benchmarks.json"
        report_path.parent.mkdir()
        report_path.write_text(
            json.dumps(native_report(seconds=(1e-8,) * 7, cases=CURRENT_CASES))
        )
        env = dict(
            os.environ,
            RUNNER_TEMP=str(workspace),
            GITHUB_SHA=REVISION,
            GITHUB_REPOSITORY="synthetic/repository",
            GITHUB_RUN_ID="101",
            GITHUB_RUN_ATTEMPT="1",
        )
        subprocess.run(["bash", "-e", "-c", script], cwd=workspace, env=env, check=True)
        (item,) = history.load_history(workspace / "cpu-history")
        self.assertEqual(item["case_set"], "cpu-v2")
        self.assertEqual(item["repetitions"], 7)
        self.assertEqual(len(item["cases"]), 3)

    def test_readme_gets_working_relative_links_only_with_retained_data(self):
        self.root.mkdir()
        readme = self.root / "README.md"
        readme.write_text(
            "Policy before\n<!-- cpu-history:start -->\nNo data yet.\n<!-- cpu-history:end -->\nPolicy after\n"
        )
        self.add()
        content = readme.read_text()
        self.assertIn("![CPU throughput history](history.svg)", content)
        self.assertTrue((self.root / "history.svg").exists())
        self.assertTrue((self.root / "index.md").exists())
        self.assertNotIn("No data yet", content)
        self.assertTrue(content.startswith("Policy before\n"))
        self.assertTrue(content.endswith("Policy after\n"))
        before = self.snapshot()
        history.render(self.root)
        self.assertEqual(before, self.snapshot())


class HistoryPublicationTests(unittest.TestCase):
    """Run the real publisher shell against a local bare repo and a fake gh CLI."""

    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="msc-publication-test-")
        self.addCleanup(temporary.cleanup)
        self.base = Path(temporary.name)
        self.invocation = 0
        self.remote, self.owner = self.base / "remote.git", self.base / "owner"
        self.git(self.base, "init", "--bare", str(self.remote))
        self.git(self.base, "clone", str(self.remote), str(self.owner))
        self.configure(self.owner)
        self.git(self.owner, "switch", "-c", "main")
        source = Path(__file__).resolve().parents[1]
        (self.owner / "tools").mkdir()
        (self.owner / "docs/benchmarks").mkdir(parents=True)
        shutil.copy(source / "tools/benchmark_history.py", self.owner / "tools")
        shutil.copy(
            source / "docs/benchmarks/README.md", self.owner / "docs/benchmarks"
        )
        self.commit(self.owner, "chore: initialize synthetic repository")
        self.git(self.owner, "push", "origin", "main")
        workflow = (source / ".github/workflows/benchmarks.yml").read_text()
        final_step = workflow.split("name: Append retained observation", 1)[1]
        self.script = textwrap.dedent(final_step.split("        run: |\n", 1)[1])
        self.fake_cli()

    def git(self, cwd, *args):
        return subprocess.run(
            ["git", *args],
            cwd=cwd,
            check=True,
            capture_output=True,
            text=True,
            env=dict(
                os.environ, GIT_CONFIG_GLOBAL=os.devnull, GIT_CONFIG_SYSTEM=os.devnull
            ),
        ).stdout.strip()

    def configure(self, repo):
        for key, value in (
            ("user.name", "Synthetic test"),
            ("user.email", "test@example.invalid"),
            ("core.hooksPath", "/dev/null"),
        ):
            self.git(repo, "config", key, value)

    def commit(self, repo, message):
        self.git(repo, "add", ".")
        self.git(repo, "commit", "-m", message)

    def fake_cli(self):
        directory = self.base / "fake-bin"
        directory.mkdir()
        cli = directory / "gh"
        cli.write_text(
            '#!/bin/sh\ncase "$1 $2" in\n"auth setup-git") exit 0;;\n"pr list") exit 0;;\n"pr create") echo "https://example.invalid/synthetic-pr";;\n*) exit 99;;\nesac\n'
        )
        cli.chmod(0o755)

    def publish(self, run_id):
        self.invocation += 1
        revision = self.git(self.owner, "rev-parse", "main")
        repo = self.base / f"publisher-{run_id}-{self.invocation}"
        self.git(self.base, "clone", "--branch", "main", str(self.remote), str(repo))
        self.configure(repo)
        runtime = self.base / f"runtime-{run_id}-{self.invocation}"
        self.last_runtime = runtime
        runtime.mkdir()
        report = runtime / "native.json"
        report.write_text(json.dumps(native_report(revision)))
        preview = runtime / "cpu-history"
        history.add_report(preview, report, metadata(revision, run_id))
        env = dict(
            os.environ,
            GIT_CONFIG_GLOBAL=os.devnull,
            GIT_CONFIG_SYSTEM=os.devnull,
            RUNNER_TEMP=str(runtime),
            REPORT_KEY=f"{revision}-{run_id}-1",
            GITHUB_STEP_SUMMARY=str(runtime / "summary"),
        )
        env["PATH"] = str(self.base / "fake-bin") + os.pathsep + os.environ["PATH"]
        subprocess.run(
            ["bash", "-e", "-c", self.script],
            cwd=repo,
            env=env,
            check=True,
            capture_output=True,
            text=True,
        )
        return repo

    def test_publisher_preserves_pending_history_and_reuses_squash_merged_branch(self):
        first = self.publish(101)
        original = self.git(first, "rev-parse", "HEAD")
        repeated = self.publish(101)
        self.assertEqual(self.git(repeated, "rev-parse", "HEAD"), original)
        second = self.publish(102)
        root = second / "docs/benchmarks"
        self.assertEqual([r["run_id"] for r in history.load_history(root)], [101, 102])
        self.git(self.owner, "fetch", "origin")
        self.git(
            self.owner, "merge", "--squash", "origin/automation/cpu-benchmark-history"
        )
        self.commit(self.owner, "chore(bench): merge synthetic history")
        (self.owner / "new-source.txt").write_text("Synthetic subsequent source change")
        self.commit(self.owner, "feat: synthetic source change")
        self.git(self.owner, "push", "origin", "main")
        third = self.publish(103)
        self.assertEqual(
            [r["run_id"] for r in history.load_history(third / "docs/benchmarks")],
            [101, 102, 103],
        )
        self.assertTrue((third / "new-source.txt").exists())
        self.assertIn("History proposed", (self.last_runtime / "summary").read_text())

    def test_publisher_merges_independent_main_history_without_losing_pending_runs(
        self,
    ):
        self.publish(101)
        revision = self.git(self.owner, "rev-parse", "main")
        report = self.base / "independent.json"
        report.write_text(json.dumps(native_report(revision)))
        history.add_report(
            self.owner / "docs/benchmarks", report, metadata(revision, 201)
        )
        self.commit(
            self.owner, "chore(bench): retain independent synthetic observation"
        )
        self.git(self.owner, "push", "origin", "main")
        latest = self.publish(102)
        runs = history.load_history(latest / "docs/benchmarks")
        self.assertEqual([r["run_id"] for r in runs], [101, 102, 201])
        self.assertEqual(len(list((latest / "docs/benchmarks/data").glob("*.json"))), 6)


if __name__ == "__main__":
    unittest.main()
