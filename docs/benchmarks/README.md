# CPU benchmark version history

The optional `benchmark observations` workflow measures three CPU cases on
GitHub-hosted Ubuntu runners using the existing GCC Release build. It remains
nonrequired, with no fixed performance threshold. GPU timings need a suitable
machine and are outside this hosted history. See the
[M3 measurement contract](../milestones/m3-benchmarking.md) and
[build/run instructions](../../CONTRIBUTING.md#rendering-benchmarks).

<!-- cpu-history:start -->

No published CI observations are checked in yet. The first accepted history PR
will add the SVG and links to the version table and machine-readable index here.

<!-- cpu-history:end -->

## Retained evidence and statistics

After a successful trusted **push to `main`**, the workflow prepares:

- `data/<full-revision>-<run-id>-<attempt>.json`: the original native report,
  byte-for-byte, including all repetition and aggregate rows and context;
- a matching `.meta.json`: CI repository/run/attempt, runner label/image,
  native report checksum, case-set version, repetition count, revision and UTC
  report date;
- `history.svg`: panels for 1M coordinate conversions/s and shared frame
  preparations/s at 1/30 s and 1/60 s exposure. The 4M coordinate panel appears
  when retained reports include that case;
- `index.md` and `index.json`: dated commit/run links, workload sizes, median CPU
  and elapsed rates, rate CVs, repetition counts, raw JSON links and full cohort
  identities. The README image is inserted only when its files exist.

The SVG uses **CPU-time throughput**, not wall-clock throughput. For each native
iteration row, the generator computes `1 / cpu_seconds_per_operation` and
`1 / elapsed_seconds_per_operation` independently, then takes the median of
those repetition rates. It never inverts a median time or pools batches with
different iteration counts. CV is sample standard deviation divided by the
arithmetic mean **of rates**, expressed as a percentage; one repetition has no
CV. Whiskers show repetition minimum/maximum, not confidence intervals. These
are variation across repetition means within a process, not per-operation tail
latencies or independent fresh-process trials.

Current CI records `case_set: cpu-v2` and requires all seven indexed repetitions
of the 1M coordinate case and both shared-frame exposures. Metadata without
`case_set` uses the legacy `cpu-v1` set, which requires the 4M coordinate case
in addition to the three current cases. Each retained report uses its recorded
repetition count. Validation also requires positive finite timings, consistent
native time units/counters and workloads, and a clean matching Release revision.
Native aggregate rows are retained but ignored for statistics. Any failed/skipped
row, missing case, duplicate/missing repetition, case outside the declared set,
dirty/debug/dry-run build or invalid report rejects the entire observation. The
original raw report upload still runs after benchmark/validation failure, if a
report exists, preserving error evidence in the **30-day artifact**. Failed-run
JSON is not added to permanent published history.

## Comparable cohorts

Lines connect only matching cohorts, separately for each workload. Identity
includes compiler/version, build type, flags/options, language settings,
sanitizer state, Google Benchmark version/build type, fixture identity/seed and
available fixture/replay metadata, workload label/count/exposure/threads,
scheduling inputs, CPU model/count/reported MHz/caches, reported OS/kernel and
architecture, runner label and runner image version. Available CPU-scaling and
ASLR states also participate. The image fallback includes the run ID if a hosted
image version is unavailable, deliberately preventing a comparable line across
unidentified runner images. Hardware/image changes remain visible in the raw
context, cohort identities and SVG tooltips; observations identify CPU model,
commit, run and date under the chart.

Source revision and source/build-input fingerprints identify each observation
but are **excluded from the cohort** so versions can be compared. Host names,
load averages, timestamps and invocation/output paths are also excluded. A new
fixture or workload meaning must change its recorded identity. Matching reported
hardware does not imply the same physical host, frequency, contention or load.
Shared-runner results are observations: there is no automatic better/worse
verdict, regression gate or optimization claim.

## Publication and repository setup

PR and manually dispatched runs only generate read-only artifacts. Only a
successful `push` run for `refs/heads/main` can enter the separate publication
job. Native JSON and the complete SVG/index preview remain downloadable for
30 days even when publication is disabled.

To opt into automated PR publication, configure repository secret
`BENCHMARK_HISTORY_TOKEN` with a repository-scoped fine-grained PAT (or a valid
GitHub App installation token) granting **Contents: read/write** and
**Pull requests: read/write**. Its identity must be allowed to create/update the
automation branch and open PRs; repository/organization Actions policy must
permit this. An installation token stored as a secret expires and needs renewal;
this workflow does not mint or refresh credentials. No token is needed for normal
benchmark runs. Missing credentials produce an explicit job summary and skip
publication. The built-in `GITHUB_TOKEN` retains read-only permissions and is
used only to download this run's artifact. There is deliberately no built-in-token
publication fallback: it does not provide ordinary unattended PR CI; see
[GitHub's token-trigger rules](https://docs.github.com/en/actions/concepts/security/github_token#when-github_token-triggers-workflow-runs).

Publication appends normal commits to `automation/cpu-benchmark-history` and
opens or updates one rolling PR. It merges current `main` into that branch,
retains all earlier unmerged raw reports/metadata and regenerates derived files.
Only conflicts in generated indexes/image/README are resolved automatically;
other conflicts fail for review. Run/attempt identity is immutable and idempotent:
a rerun attempt gets a separate entry; adding the same entry twice changes
nothing, while conflicting bytes fail. Nothing prunes permanent history. Jobs
queue rather than cancel each other (GitHub's `queue: max` has a 100-pending-job
limit); failed/cancelled publications keep their run artifacts for recovery.

The workflow never pushes to `main`, force-pushes, approves, bypasses protection
or enables automatic merging. Keep the existing required `quality` check and
normal PR review/merge process; leave benchmark observations optional. The
publication token lets ordinary PR CI run. History-only paths are ignored by
the benchmark workflow to prevent publication loops; `quality` has no such path
filter and still checks the history PR. Do not edit the automation branch by
hand. After merging or closing a PR, subsequent runs can reuse its branch; if
you intentionally reject pending observations, delete the branch too.

## Regeneration and recovery

Use only published CI observations for this public history. Do not import local
machine reports or personal metadata. Tests construct synthetic reports and
write their SVGs only in temporary directories, without adding fake results.

Rebuild the checked-in graph/index from retained reports, without running a
benchmark or accessing the network:

```sh
python3 tools/benchmark_history.py render
python3 -m unittest discover -s tools -p 'test_benchmark_history.py'
```

For a failed publication, recover that trusted run's history-preview artifact
before it expires, preserve its new `.json`/`.meta.json` pair under `data/`, and
regenerate on a topic branch for normal review. `add --help` documents the input
command used by CI. The generator is Python standard-library only and validates
all retained reports/checksums before rendering; raw JSON is never rewritten.
