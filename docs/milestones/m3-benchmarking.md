# M3 — Benchmarking and regression evidence

M3 establishes a repeatable baseline for production horizon selection and star
rendering, with matched comparisons, observed process RAM and declared data
sizes. Use the [engineering closeout](#engineering-closeout) for the accepted
scope and the earlier slice records for measurement details.

<a id="implemented-first-slice"></a>

## Implemented suite

Google Benchmark 1.10.0 supplies scheduling, repetitions, statistics and native
report serialization. MSC supplies production cases, deterministic fixtures,
strict output/config resolution, offscreen GPU timing and build identity. The
normal viewer and its algorithms/shaders are unchanged.

| Case | Workload | Timed region |
| --- | --- | --- |
| `cpu/startup/pack_instances/{N}` | N generated records in source order | Allocating instance packing with scoped thread CPU/wall timing; see slice 9 |
| `renderer/startup/instance_buffer_setup/{N}` | N prepacked records, existing context | Fresh VAO/VBO upload/attribute setup through completed `glFinish`; see slice 9 |
| `cpu/icrs_to_enu/{N}` | Varied deterministic directions, observer locations and sidereal angles | One batch of production coordinate conversions into a preallocated output buffer |
| `cpu/scintillation_frame/30`, `/60` | 256 varied deterministic times at 1/30 or 1/60 s exposure | Production shared 24-band preparation, once per frame rather than once per star |
| `gpu/production_render/{N}` | N submitted generated records, 1280×720, fixed 1/30 s exposure | Complete production star accumulation and display render, in 16-frame deterministic batches |
| `gpu/production_render_passes/{N}` | Same generated records, settings and replay as the baseline | Separate instrumented complete render with elapsed GPU intervals for the star and display passes |
| `gpu/production_render_passes/rays/{N}/{R}` | N submitted records, R=12/24 rays; other settings match the four-ray reference | Same pass probe, measuring production ray-profile sensitivity |
| `gpu/experiment_render_passes/twinkle_identity/{N}` | N submitted records; same four-ray workload and replay | Benchmark-only unit-gain vertex variant with the same full/star/display probe; see slice 4 |
| `gpu/experiment_render_passes/flat_profile/{N}`, `flat_profile_twinkle_identity/{N}` | N submitted records; constant-density full quads, with production or unit-gain vertex light | Same full/star/display probe; changed-appearance whole-program sensitivity, see slice 6 |
| `gpu/render_workloads/render_passes/concentrated/{N}/1280/720` | Matched records with a bounded central-position transform | Production full/star/display probe; concentration sensitivity, see slice 8 |
| `gpu/render_workloads/render_passes/limitingmag2.5/{N}/1280/720` | Same records, magnitude cutoff 2.5 | Production full/star/display probe; visibility-selection sensitivity |
| `gpu/render_workloads/render_passes/resolution/{N}/1920/1080` | Same records, larger attachments; pixel-sized profiles unchanged | Production full/star/display probe; resolution sensitivity |

N follows the [count-selection contract](#slice-5--count-sweeps-and-scaling-analysis).
Automatic selection uses the 1 000 000-source reference and registers 15
ordinary cases. Star counts apply to the same invocation as the enabled
experiments. Coordinate conversion, scintillation and image-grid kernels are
fixed workloads. See [slice 13](#slice-13--fixed-coordinate-workload-and-compact-footprint)
for current registration and presentation.

Fixture generation, context initialization, shader compilation, attachment resize,
the initial warm replay and report writing are outside timed loops. Allocation/
upload is untimed for the existing rendering cases; slice 9 separately measures
allocating instance packing and completed buffer setup. Coordinate outputs are consumed and checked against an independent
Cartesian basis calculation and unit norm outside timing. Shared scintillation
outputs are consumed and checked for finite, bounded frame coefficients.

The rendering fixture is a seeded isotropic sphere with varied magnitudes,
RGB8 colours and deterministic keys. It includes below-horizon, magnitude-rejected
and outside-view sources. Reports distinguish submitted, above-horizon,
magnitude-eligible and estimated geometric candidates. Candidate counts are a CPU
double-precision footprint estimate, not exact shader clipping or fragment counts.
These are generated benchmark fixtures, not a new product synthetic-sky feature
or evidence that a real million-row catalogue renders completely.

GPU timing requires a supported 64-bit OpenGL timestamp counter around a whole batch; results
are retrieved after the batch. CPU submission is measured separately around
production render calls and can include driver stalls. GPU elapsed time can
include submission starvation; it is not an isolated shader busy-time counter.
Native Google Benchmark CPU time covers the host loop and query overhead and
must not be interpreted as submission cost or all blocked wall time. These overlapping times
cannot simply be added. No window is displayed and no swap/presentation FPS is
measured. The actual GL vendor, renderer, version and backend are reported;
unsupported cases produce errors and a failing exit status. The benchmark never
forces a software provider.

## Output and reproduction

See [Contributing](../../CONTRIBUTING.md#rendering-benchmarks) for build commands,
filtering and the complete format/destination table. Benchmark output defaults
are read only when needed from `[benchmarks] formats` and `json_output` in the
normal config location. Missing consumed defaults fail without repairing or
creating configuration. Explicit CLI values bypass config contents. A sole
`none` format or a `none` destination disables the entire invocation with a warning
and successful return; no benchmarks or report are produced. This supersedes the
earlier proposal that every invocation must always create an artifact.

Active JSON output is one native Google Benchmark document containing context,
all repetition records, aggregate summaries and case errors. Human-readable
console output is optional and uses compact CPU-operation and GPU-frame tables.
CPU tables show median per-repetition durations and full ops/s; all console CVs
describe durations. GPU tables use ms/frame, with baseline host submission in
us/frame. Any failed repetition makes the whole case summary unavailable; errors
remain visible. Successful output omits
batch/status columns and explanatory footers; `msc_bench legend` supplies the
statistics and stage reference. Human rows show every selected count, including
failed cases, under ascending exact, space-grouped `Count:` headings; fixed
workloads appear separately. JSON retains every measured size. This supersedes
the earlier slice 5 reference-only display policy.
See the [field and statistics definitions](../../CONTRIBUTING.md#rendering-benchmarks).
Console colours are always enabled for human results; JSON has no presentation
escapes. Seven repetitions are the MSC default, with CLI/environment
overrides. Interactive stderr shows elapsed time and the current case on one
line, refreshed every 250 ms and on case changes. Its wall time includes setup
and calibration and is separate from case timings. Active ordinals and completed
case counts come from native selection/Setup/report events; selection preflight
is outside that clock and executes no workloads. Repetitions and calibration do
not create new case ordinals. With interleaving, ordinals can revisit earlier
cases while completed counts remain monotonic. Failed cases count as processed.
A destination filename is literal, without an implicit `.json` suffix. JSON
stdout remains machine-readable. Results are written after timed work; there are
no per-case sidecars or a Python runtime orchestrator.

Build context identifies compiler, configuration, flags, revision, dirty state,
source/build input fingerprints and fixture/replay identity. Relevant tracked
and untracked first-party source inputs contribute to the fingerprint. Native
host context and GPU identity supplement this information. A commit alone does
not identify an uncommitted executable.
Original arguments, output/config provenance, CPU model and OS/architecture are
included. Scheduling fields distinguish reconstructed CLI/environment/default
inputs from the filter observed through a public framework getter; actual
iterations remain in the measured rows. Unconsumed config contents are not read
or fingerprinted.

Native timing columns are means per batch. Explicit `raw_*` counters retain
repetition iteration counts and accumulated batch timings; per-operation and
per-frame counters state their units in their names. Repetition means are not
raw per-frame samples or evidence of frame tail latency. Native aggregates do
not turn within-process repetition into independent fresh-process observations.
Use an optimized build without coverage or sanitizers for performance evidence.
Debug and instrumented execution verifies correctness only.

The optional benchmark workflow retains its existing four coordinate/shared-frame
history cases: coordinate conversion at 1M/4M and both fixed shared scintillation
exposures. It selects only `^cpu/(icrs_to_enu|scintillation_frame)/` on PR/main and
manual dispatch, retaining versioned JSON artifacts for 30 days. Scoped packing
remains in full-suite JSON and normal comparisons, outside this history cohort;
slice 9 adds no history schema. Extending hosted history to packing requires a
separate schema/cohort task. The workflow is not a
required merge check and imposes no noisy shared-runner performance threshold.
Small software-OpenGL correctness tests run in quality CI; hosted CPU observations
do not establish discrete-GPU performance.

## Comparison and future measurement work

Comparison is analysis of matched results, not an automatic claim that a faster
number is an improvement. Match case/fixture, resolution, exposure, compiler,
flags, backend/hardware and run conditions. Compare absolute/relative changes
and variability across repetitions and, when needed, fresh processes. Google
Benchmark's comparison tooling can consume the native schema; MSC context must
also be checked before interpreting its deltas. Keep bulky local results under
ignored `benchmark-results/`, not tracked source.

Future algorithm and optimization work can add evidence for:

- controlled GPU isolation experiments that preserve the production baseline;
- further selection/projection and initialization boundaries beyond slice 9,
  binary-prefix loading and scene construction when warranted;
- real-catalogue workloads and broader distribution/brightness studies beyond
  the bounded synthetic conditions in slice 8;
- attributable CPU/GPU bytes, transfer volume, peak RSS and fresh-process repeats;
- profiler evidence and before/after optimization experiments with retained
  correctness, sampled pixel checks and picture freeze/resume behavior.

Do not optimize, introduce concurrency/SIMD/CUDA or implement a zone/tier strategy
without measured evidence. Correctness tests, timings and profiling answer
different questions; no suite can promise to detect the cost of every source-line
change or cover every possible interaction.

<a id="proposed-slice-2--review-pending"></a>
<a id="slice-2--approved-scope-implementation-deferred"></a>

## Slice 2 — production render pass attribution

The owner accepted this bounded scope on 2026-12-09 and authorized implementation
on 2026-12-10. It attributes full production rendering to the star and display
passes while retaining an independent baseline without per-pass probes.
Controlled shader variants and additional CPU reference cases remain later work.

### Cases and workload

All six existing cases remain. The two added cases are:

- `gpu/production_render_passes/1000000/manual_time`
- `gpu/production_render_passes/4000000/manual_time`

The added cases reuse the generated fixture/seed, submitted counts, 1280×720 resolution,
1/30 s exposure and deterministic 16-frame replay, with the same untimed warmup.
`gpu/production_render` remains the baseline without per-pass probes.

### Shared production boundaries

`src/render/appearance_trial_draw.cc` and its private header expose the existing
`draw_stars()` and `display()` pass functions internally. Minimal frame setup
(`glViewport`) and final error validation are shared private helpers. Both paths
keep the same setup → stars → display → validation order. The display pass relies
on state left by the star pass. One error check after the whole frame and its
existing error text are preserved.

The star interval includes accumulation-buffer binding/clear, blend/program/
attribute state, uniform setup and star drawing. Display includes the final
framebuffer/program/texture state and fullscreen display draw. These are elapsed
GPU intervals for complete passes, not isolated shader busy-time measurements.
Public viewer APIs, shaders, rendering coefficients and source membership retain
their current behaviour.

### Measurement contract

The fixed pool is allocated before timing: three timestamp markers per frame (before
stars, after stars, after display), plus two outer batch markers: **50 active
queries for 16 frames**. Retrieval waits for the outer endpoint before reading
earlier markers; queries are reused after retrieval. The existing warmup
completion remains outside measurement. There are no waits or `glFinish` calls
between passes or frames.

Support, GL errors and timestamp ordering are validated before unsigned subtraction.
Genuinely measured zero pass intervals at timer resolution are permitted;
unsupported/error states are failures rather than zero-cost measurements. Query
allocation failures and context/resource destruction preserve RAII cleanup. A
failed draw invalidates its batch; the timer is discarded before creating a
fresh one, rather than reusing unread queries.

Per-case values include:

- `gpu_star_pass_seconds_per_frame`;
- `gpu_display_pass_seconds_per_frame`;
- `raw_gpu_star_pass_total_seconds` and `raw_gpu_display_pass_total_seconds`;
- existing whole-batch elapsed totals and actual frame/iteration counts;
- `gpu_pass_probe_version` and `gpu_timestamp_markers_per_batch` for case-specific
  probe identity.

The outer elapsed time supplies Google Benchmark manual timing. Pass sums need
not equal the whole batch: inter-frame gaps and instrumentation are included
differently. The instrumented case omits a pure CPU-submission claim; the existing
baseline retains that measurement. A separate compact console table shows
full/star/display GPU milliseconds per frame, with detailed evidence in JSON.
Baseline and pass-probe timer descriptions have separate metadata keys in mixed
reports. Matched baseline/instrumented runs expose probe cost.

### Implementation and validation

Implementation covers the private renderer boundaries, benchmark GPU query/case
code, a dedicated pass-query helper and compact console formatting. Catalogue and
scene construction are outside this change.

Tests compare float accumulation and final pixels between the normal renderer
and instrumented path across the replay, including disturbed viewport, resize,
overlapping/edge/magnitude cases and retained freeze/resume checks. Query
ordering, lifecycle, errors, frame accounting and missing CPU-submission display
also have focused coverage. Verification results are recorded in the
[development entry](../development-history/2026-12-10.md). No fixed timing
threshold, shader variants, optimization, new counts/resolutions,
memory/upload/loading cases or temporary `make_m1_scene` benchmark are included.

## Slice 3 — ray-profile scaling

Authorized on 2026-12-10, this slice adds four cases to the existing eight:

| Stars | Existing instrumented reference | New ray counts |
| --- | --- | --- |
| 1M | 4 rays | 12 and 24 |
| 4M | 4 rays | 12 and 24 |

The new family is `gpu/production_render_passes/rays/{N}/{R}/manual_time`, where
the two native arguments are submitted records and ray count. The production
GLSL is reused unchanged. The fragment shader's `main()` ray loop calls
`ray_profile()` and `pixel_width()` for directional projections, one-sided
rejection, pixel convolution, Gaussian falloff and weighted ray accumulation.
The existing four-ray instrumented rows provide a matched-probe reference.

Only `TrialSettings::ray_count` changes. Brightness, limiting magnitude,
core/halo/ray fractions, widths, support radius, geometry, instance order, input
fixture and replay remain fixed. The selected settings are passed consistently
through initialization, warmup and every measured frame. Ray directions and
normalized weights change with count, so spatial light distribution also changes.
These are complete-pass sensitivity measurements; timing differences are not
an additive standalone cost per ray and need not scale linearly.

The 1280×720, fixed 1/30 s exposure, sixteen-frame replay and warmup remain. The
same 50-marker probe reports full/star/display elapsed GPU time, raw totals and
frame counts, without a pure CPU-submission claim. Per-case `ray_count` and
`gpu_workload_version` identify the workload in JSON, including the original
four-ray GPU cases. Fixture creation, compilation, instance conversion/upload,
`initialize_rays()`, attachment allocation, warmup completion, correctness
readbacks and report writing remain outside timing.

### Case progress contract

The initialized framework selects cases through a preliminary public
`RunSpecifiedBenchmarks()` call whose reporter returns false from `ReportContext`.
This gives the exact filtered total without constructing runners, calling Setup
or executing fixtures/GL work. Registration and initialization occur once; the
real measurement run uses the same registry and selection state. Preliminary
diagnostics are captured without duplicate context registration or stdout noise.

`[3/12; 2 done]` means the current case received ordinal three on its first Setup,
among twelve selected cases, and two native cases have finished reporting all
repetitions. All range arguments and thread count identify started cases;
calibration, warmup and repeated Setup calls reuse their ordinal. Completion
counts deduplicate native iteration identities and ignore aggregate rows. Failed
cases count as processed, not passed. Interleaving may revisit an earlier ordinal;
the completed count remains monotonic. No repetition number, ETA or time
percentage is inferred.

Progress stays on one stderr line at 250 ms refresh, with a final newline only.
Pipes have bounded plain start/end messages. Empty or invalid selections fail
with diagnostics and the existing empty JSON report, without successful `0/0`
completion. Help/list/disabled paths retain no-work behavior. Final metadata
records `msc_case_counter_total`, `msc_case_counter_started`,
`msc_case_counter_done`, counter version and numbering semantics. The clock
includes benchmark setup/warmup/calibration and excludes selection preflight.

### Validation boundary

Tests cover native selection with zero Setup/body/teardown calls, filtered totals,
two-argument case identity, repeated/interleaved sequences, failure processing,
raw/aggregate report groups and live terminal output. Graphics checks compare
normal and instrumented float accumulation/final pixels at 4/12/24 rays, retaining
viewport, resize, overlap, magnitude, clock and freeze/resume regressions. Uniform
checks cover actual ray count, finite normalized weights and fixed support; image
differences across ray counts are expected.

The new cases are benchmark-only. No viewer controls, personalization schema,
shader variants, selection algorithms, concurrency, new resolutions or new
submitted sizes are introduced. Verification results are in the
[development entry](../development-history/2026-12-10.md).

## Slice 4 — twinkle-identity experiment

Authorized on 2026-12-10: exactly two cases,
`gpu/experiment_render_passes/twinkle_identity/{1000000,4000000}/manual_time`,
bring the suite to **14 cases: 4 CPU and 10 GPU**. Match each against the existing
four-ray `gpu/production_render_passes/{N}/manual_time` case, retaining all prior
cases and their native identity. No additional ray matrix or neutral-reference
timed case is registered.

The benchmark-only vertex source replaces only the gain expression `twinkle()`
with `vec3(1.0)` inside `perceived_colour(catalogue_colour * …)`. Desaturation,
luminance, magnitude scaling and brightness retain their order. Production vertex
source, fragment/display sources and packed instance layout remain unchanged.
Twinkle is evaluated on four submitted vertices per star; shared CPU frame
preparation is a different operation. Runtime strength zero is a correctness
reference, not proof that the compiler removes the dependency chain.

Keep the fixture/seed/order, 1M/4M submitted records, 1280×720, four rays and their
weights/directions, support, rejection, fixed 1/30 s exposure, sixteen clocks,
warm replay and repetition policy. Preserve setup → stars → display → validation,
including CPU animation/frame preparation and uniform calls. Initialize rays on
the actual variant program; inactive twinkle uniforms may legitimately have
location -1. Variant selection is explicit, separate from the native ray argument.

The unchanged 50-marker probe supplies outer manual batch time, full/star/display
seconds per frame, raw totals and frame counts. Instrumented production and
experimental rows share the pass table and make no host-submission measurement
claim. Compilation/linking, packing/upload, allocation, warmup completion,
correctness readback, query retrieval and reporting stay outside GPU intervals.
Per-case shader variant, workload, ray and probe identity support matching; mixed
report metadata must distinguish production and experimental sources.

Validation must retain production CPU-versus-vertex-light checks and compare unit
gain with production at zero strength: vertex light, finite deterministic float
accumulation and final pixels, with justified tolerances on overlap, edge and
rejected-star fixtures. Normal/probed equivalence is required for each variant.
Animated production and unit-gain images may differ; no compensating colour,
exposure or brightness change is authorized.

This measures whole-render sensitivity to bypassing twinkle, including compiler,
register/input/uniform activity, changed light and possible submission starvation.
It does not isolate additive twinkle ALU cost or establish a bottleneck, improvement
or unchanged display timing. No viewer feature, production appearance change,
optimization, extra CPU case, loading/upload measurement or expanded workload is
included. Slice 4 verification is recorded in the
[development entry](../development-history/2026-12-10.md); M3 stays open.

## Slice 5 — count sweeps and scaling analysis

The owner approved resource-bounded automatic sweeps, reference-only human rows,
validated scaling analysis and optional inline estimates. Production algorithms,
shaders, deterministic fixture ordering, ray variants, replay and resolution
remain unchanged. Combined slice 5 validation passes; see the verification record below.

`--benchmark_reference`, `--benchmark_counts` and
`--benchmark_memory_budget_mib` resolve through strict consumed defaults; exact
syntax, default values, budget limits and config bypass examples are in
[Contributing](../../CONTRIBUTING.md#rendering-benchmarks). Metadata retains the
reference, selected counts, provenance, budget and automatic omissions/reasons.
The budget uses checked planned explicit CPU/GPU buffers at peak one-case demand,
not measured RSS or opaque driver memory. Explicit lists fail rather than truncate.

Each scaling group preserves function, all arguments except N, ray/shader/probe
identity, timing and thread/scheduling settings. Native aggregate rows do not
train models. Per-count inputs are medians of actual finite positive repetition
values; at least four distinct sizes and two repetitions per size are required.
Any failed source case invalidates its group. Zero pass durations remain valid
measurements but cannot support these positive-duration models.

Coordinate CPU and elapsed models fit total batch seconds
(`seconds_per_operation * N`); GPU full/star models fit seconds/frame. The model
is nonnegative affine `a + b*N`, with `a` in seconds and `b` in seconds/star.
Final-image conversion and baseline CPU submission may use constant models.
Leave-one-size-out heldout relative prediction error must be at most 10% at every
size for status `validated`; inadequate data, invalid timings or poor validation
produce status `unavailable` and a reason. Fits summarize observed scaling over
the measured interval; they do not prove Big-O complexity or isolate shader work.

JSON preserves native context, repetitions, aggregates, counter names and error
nulls, adding a versioned top-level `msc_scaling` object. It records analysis
options, model family/metric/kind, coefficients/units, source sizes/range, heldout
validation and availability reasons. `--benchmark_predict=N` optionally records
positive finite predictions for validated models. Predictions are restricted to
the measured interval unless extrapolation is explicitly enabled; status is
`measured_range`, `extrapolated` or `unavailable`. No synthetic measured rows or
confidence intervals are introduced. A separate human Estimated times table uses
ms/batch for coordinate work and ms/frame for rendering, retaining reference
measurements unchanged.

The existing [CPU version history](../benchmarks/README.md) stays a fixed 1M/4M
CI observation series. Its throughput/rate-CV statistics remain as documented;
console CVs now describe durations. This slice adds no offline estimator or
runtime orchestration. Combined validation passes 376 tests in ordinary, leak-enabled sanitizer and
coverage builds, 20 hardware OpenGL checks and a 32-case, seven-repetition
optimized run. C++ line coverage is 90.4%. See the
[verification record](../development-history/2026-12-10.md). M3 remains open.

## Slice 6 — flat-profile dependency experiments

The approved experiment adds two benchmark-only families, over every configured
submitted count N:

- `gpu/experiment_render_passes/flat_profile/{N}/manual_time`;
- `gpu/experiment_render_passes/flat_profile_twinkle_identity/{N}/manual_time`.

Together with production and the existing twinkle-identity family, they select
four programs:

| Vertex gain | Production fragment | Flat fragment |
| --- | --- | --- |
| Animated production | `production` (0) | `flat_profile` (2) |
| Unit gain | `twinkle_identity` (1) | `flat_profile_twinkle_identity` (3) |

Flat-only uses byte-identical production vertex source; combined identity uses
the existing single gain-expression replacement. The production shader file and
display shaders retain their original bytes. A private initialization overload
accepts both sources, links the selected pair, and initializes rays on that actual
program. Ordinary overloads forward the original production sources. Uniforms
removed by compiler optimization may legitimately have location −1.

The flat fragment writes `vec4(star_light * D, 0.0)`, with positive finite
`D = 1/(4*R*R)` from the existing `support_radius` uniform. The unchanged
`set_profile()` upload sets R from the selected widths and support setting;
density is not a hardcoded default. It bypasses the fragment Gaussian,
pixel-width convolution, ray-profile evaluation and profile/ray loop. Per-star
colour, perceived-colour fading, magnitude, brightness, and applicable twinkle
remain dependencies of the output. The original projection, four-vertex quad,
horizon/magnitude rejection, support and clipping remain. There is no discard or
support shrink. RGBA32F additive accumulation and the final tone-map/sRGB display
pass are shared unchanged.

The continuous, unclipped square integral of this flat profile is `star_light`.
Rasterized coverage and clipping affect actual pixel sums; this is neither an
exact raster-flux guarantee nor production-image/flux equivalence. The new
families use four-ray settings only; the existing 12/24-ray families remain.
All configured counts use the same deterministic fixture/order, 1280×720,
brightness, support, 1/30 s exposure, sixteen-frame replay and warm completion.
The suite has **8K+2 cases** for K configured counts: ten with the current
automatic singleton default, or 42 for five explicitly configured counts.

The unchanged 50-marker probe supplies outer manual batch time and full/star/
display elapsed intervals. Seven repetitions remain the default. Initialization,
compilation, packing/upload, allocation/resize, warm completion, correctness
readbacks and reporting stay outside measured intervals. Experimental pass rows
add no CPU-submission metric. Native JSON retains existing counters and records
`gpu_shader_variant` 0/1/2/3; flat rows additionally carry
`gpu_flat_profile_version=1`. Their labels identify the program and density
formula. Global experimental-source metadata and console/report classification
are integrated separately from shader selection.

Each new family has independent affine full/star and constant display model
candidates: six additions, 22 candidates across a complete count sweep. Existing
positive-duration, repetition-count and held-out-size requirements still govern
availability. Singleton defaults cannot validate these count models. No model
validation or speedup is promised.

These are **whole-program sensitivity** measurements. Compiler elimination of
interpolants, input/uniform activity, register use, changed light and blending
behavior can interact. Factorial contrasts do not measure additive standalone
ALU costs, establish a bottleneck, or prove an appearance-preserving optimization.
Interpret consequential differences using matched builds and fresh-process
observations as well as within-process variability.

Prepared correctness coverage reuses existing renderer/context and CPU-light/
display-transfer helpers. It checks all four source combinations, independent
stellar light times parametrized density, full-square interior/corner/outside
pixels, finite positive accumulation, overlap additivity, magnitude/colour/
brightness variation, horizon/cutoff rejection and clipped-edge contributions.
Normal/probed replay, deterministic animation/identity behavior, zero-strength
agreement, fifty-marker lifecycle and resize checks include both new programs;
production regressions remain. Scoped clang-format 23.1.1, Lizard limits,
cppcheck and whitespace checks were followed by combined software/hardware OpenGL,
ordinary/sanitizer/coverage validation and optimized measurements during slice 6.
New slice 7 changes require their own validation; previous results do not cover them.


## Slice 7 — responsive output and GPU kernels

This slice retains seven repetitions and adds six diagnostic cases. Production
shader source and ordinary viewer behaviour remain unchanged. The kernel harness
reuses production GLSL calculations, writes observable outputs and validates them
outside timing. These are throughput measurements including input/output and GL
harness overhead, rather than exclusive instruction costs inside a production draw.

| Native family | Evaluations | Production calculation |
| --- | --- | --- |
| `gpu/kernel/project_visibility/{N}/manual_time` | Four captured vertices per star | Original vertex projection and shader horizon/magnitude rejection; rasterizer clipping is not timed |
| `gpu/kernel/twinkle/{N}/manual_time` | One RGB gain per star | `twinkle()`, including deterministic phase mixing, 24 waves, colour delay and bounded response |
| `gpu/kernel/core_halo/1280/720/manual_time` | One evaluation per grid point | `pixel_width()` and the weighted core/halo `gaussian()` contributions |
| `gpu/kernel/rays/{R}/1280/720/manual_time`, R=4/12/24 | One complete R-ray sum per grid point | Production `ray_profile()` and accumulation loop |

Vertex cases use every selected submitted count. The other four cases evaluate
fixed 1280×720 grids of offsets across the support square, once per invocation.
Vertex outputs use transform feedback with rasterization disabled. Image kernels
write floating-point offscreen attachments. Independent CPU references and
finite/shape checks run before and after timing. Allocation, shader compilation,
input generation, reference checks and readbacks are excluded from measured time.
Each native timed iteration contains sixteen dispatches; raw GPU duration and
actual evaluation totals are retained. A projection input star accounts for four
evaluations. Rates and GPU ns/evaluation derive from GPU elapsed time, not host CPU
time. Fixed-grid evaluations are not rendered-star counts or presentation FPS.
Current frame/count scaling fits exclude kernels; raw kernel sizes and samples
remain available without inventing fitted frame models.

Human output groups count-dependent cases by ascending exact count and displays
fixed workloads separately. Full native identifiers remain in JSON. Console
width is selected by `--benchmark_console_width=N`, then optional TOML
`benchmarks.console_width`, with zero meaning automatic. Auto queries stdout's
terminal columns, then a valid `COLUMNS`, then uses 80 columns. Oversized tables
split into blocks and deliberately wrap narrow lines while retaining units,
precision, duration CVs, rates and inline comparison percentages. Width is
presentation metadata and does not invalidate compatible timing comparisons.
Short labels include Prod, Prod/R12/R24, Gain=1, Flat and Flat+Gain1; `legend`
explains the abbreviations and measurement boundaries.

A missing optional comparison baseline allows ordinary measurements and output.
The report records comparison skipped because the baseline is absent, with one
concise diagnostic and no delta colours. An existing malformed, unreadable or
non-file baseline remains an error. Existing baseline snapshots and alias
protection remain unchanged. A missing baseline path can also be the normal
output destination because no existing baseline is being overwritten.


### Twinkle reference precision

The original fixed 2e-5 gain tolerance rejected four generated inputs in a
1M-star native-GPU run. Stage readbacks separated ordinary float roundoff from
native cosine approximation: the latter reached 3.37e-5 near extrema, while the
observed tanh error stayed below 1e-7. The double reference and production shader
remain unchanged; the reference now packs the same float uniforms as the GPU.

The harness imposes an explicit component accuracy budget: absolute cosine error
at most 2^-14 and tanh error at most four float epsilons. This is a validation
contract, not a universal GLSL guarantee or proof for every driver. A separate
1 048 576-argument sweep over [-1500,1500], covering the legal kernel range, found
maximum cosine error 3.44e-5 and no budget exceedances on the checked provider.
Captured witness inputs remain deterministic regression fixtures, without
changing the benchmark distribution.

For epsilon equal to float epsilon, let gamma(n)=n*epsilon/(1-n*epsilon).
Each band contributes its absolute amplitude times the component cosine budget
and angular rounding bound: 2*pi*(2*epsilon+gamma(6)*(1+frequency*delay*h)).
The sum uses absolute amplitudes so cancellation cannot hide error; gamma(25)
covers products/24-term accumulation and gamma(8) covers scaling. The response
has derivative at most10, so multiply the deviation bound by10 and add32 eps for
response arithmetic and the tanh budget. Zero strength/factor has exact identity.
A separate [0.1,1.9] output-range guard remains. Bounds depend on known inputs,
never the observed result. Regressions retain all four witnesses, exercise legal
settings and reject corruption beyond the declared envelope. Performance samples
from the failed bootstrap are retained separately and are not accepted baselines.


## Slice 8 — bounded rendering conditions

All registered cases run by default; there is no profile/suite selector or new
CLI/TOML control. The optional native filter remains available. Each selected N
adds exactly three families listed above, ending in `/manual_time`. Together
with the unchanged `gpu/production_render_passes/{N}/manual_time`, they provide
four conditions without a Cartesian matrix or another reference case. The
uninstrumented baseline and all other original 16 case identities remain.

The default stays N=1 000 000 with seven repetitions. For K counts the suite has
13*K+6 cases and 91*K+42 measured repetition records before slice 9:
19 cases and 133 records at
K=1, excluding calibration/aggregates and assuming successful unfiltered runs.
Count grouping uses the first argument N, never a resolution dimension. The new
families do not enter existing count fits or predictions.

The reference uses `render_fixture(N)`, fixture `msc-m3-splitmix-sphere-v1`, seed
`0x4d53434d330001`, 1280×720, four rays, magnitude limit 6 and unchanged remaining
`TrialSettings`. All four conditions use production shaders and the same 16
replay clocks with 1/30 s exposure. The artistic ray profile defaults to four;
internal settings support 3..24. It is not a calibrated diffraction model.

- **Concentrated positions:** select z>0 with projected centre radius
  `H*hypot(x,y)/(2*z) <= H/4`. Normalize `atan2(y,x)` to [0,2π), divide the angle
  by 32, and replace x/y using the original horizontal radius. Copy z exactly,
  without renormalization; leave other records and all attributes/order intact.
  Within floating-point tolerance this preserves norm, eligibility, per-star
  twinkle inputs, projected radial distance and footprint area. It changes local
  density/blending behavior, without modeling a real catalogue cluster.
- **Magnitude limit 2.5:** change only the magnitude cutoff, submitting the same N
  records. This tests visibility rejection and reduced fragment work.
- **1920x1080:** change only dimensions to 1920×1080. Source records and pixel-sized
  profiles stay fixed; attachment, image coverage and display-pass work change.

The three additions reuse `measure_passes` and `GpuPassTimer::render_frame`,
including 50 timestamp markers per 16-frame batch. Star rendering includes HDR
clear, state/uniform setup, shared scintillation preparation, instanced projection
and rejection, vertex light and artistic core/halo/ray accumulation with additive
blending. Final image conversion samples HDR, clamps, tone maps and encodes sRGB.
The outer interval includes gaps outside the pass probes. GPU elapsed intervals
can include submission starvation; pass sums need not equal total render. These
are whole-stage sensitivities, not additive helper costs or achieved display FPS.
There is no separate CPU preparation or CPU submission metric for these cases;
native framework CPU/real batch observations remain retained.

Fixture generation/transformation, diagnostics, context/resource creation,
packing/upload, shader compilation, resize, initial warm replay and completion,
correctness readbacks, reporting and destruction stay outside timing. Checked
peak-one-case planning includes condition dimensions, attachments, diagnostic bins
and validation scratch; planned bytes are not measured RSS or VRAM.

For the new condition families, initialization/resize is followed by one
untimed validation frame at the first replay clock and a row-wise HDR readback.
The same standard sixteen-frame warm replay and completion then run immediately
before timing, with no validation readback between warm completion and the first
timed batch. Post-timing validation is unchanged. The extra validation frame is
separate from the sixteen reported warm frames; legacy cases retain their
original sequence. This protocol is covered by `gpu_render_workload_version=1`.

New rows retain submitted, above-horizon, magnitude-eligible and geometric
candidate estimates. Joint eligibility is `z>0 && magnitude<=limit`; generated and
submitted counts equal N, while catalogue-loaded count is inapplicable. CPU
footprint candidates are estimates, not measured contributors or fragments.
JSON-only concentration diagnostics count jointly eligible in-viewport projected
centres in origin-anchored, half-open 40×40-pixel tiles, retaining counted centres,
peak occupancy, tile size and grid dimensions. This is not hardware overdraw.

New-family comparison identity requires `gpu_render_workload_version`,
`gpu_render_condition`, `gpu_render_condition_version`,
`gpu_concentration_transform_version`, joint eligibility and all centre-tile
counters. Every effective numerical setting is retained under `gpu_workload_*`:
brightness, limiting magnitude, core/halo widths, halo/ray fractions, ray length
and width, support sigma, twinkle strength/zenith fraction/colour delay and picture
mode. Existing dimension, ray-count, exposure, fixture/seed, submitted/eligibility/
candidate, replay, shader and pass-probe identities remain required, as do
measurement, environment, scheduling and complete-repetition checks.
Missing/changed identity makes the affected case unavailable. These additions
are per case: original global settings, timers and kernel metadata retain their
legacy shapes and values; no new identity requirement applies to legacy cases.
An old 16-case report can therefore compare its 16 overlaps against a 19-case
report; the three additions initially show new only, without an improvement delta.
Cross-condition differences are sensitivity observations.

Tests cover reporting/classification, first-argument grouping, model exclusion,
legacy overlap and per-condition identity boundaries. Build, runtime, GL,
sanitizer and fresh-process performance validation must be recorded separately;
this contract makes no claim that those checks have run for slice 8. The
[Project roadmap](https://github.com/users/bymedeu/projects/5) remains canonical
for acceptance status and remaining M3 scope.


## Slice 9 — instance packing and buffer setup

The approved source addition introduces exactly two families per selected N,
using the existing deterministic `render_fixture(N)` seed/order and unchanged
packed layout. All legacy 19 case names, metrics, identities, shaders and display
rules remain intact. There is no profile selector, new config or new model.
Default registration is 21 cases, 147 measured repetition records at seven
repetitions; K selected counts give 15*K+6 cases and 105*K+42 records. Five counts
give 81 cases, or 80 when excluding one fixed case. The
[Project record](https://github.com/users/bymedeu/projects/5) retains local build,
runtime, GL, sanitizer and fresh-process evidence separately from this contract;
source/test definitions alone do not establish successful execution.

| Native family (each ends in `/manual_time`) | Operation and primary metrics |
| --- | --- |
| `cpu/startup/pack_instances/{N}` | Allocate and pack N instances; scoped calling-thread CPU and wall seconds per star, plus each repetition's reciprocal stars/s |
| `renderer/startup/instance_buffer_setup/{N}` | Set up fresh VAO/VBO objects from prepacked records; helper-return and completed host-wall seconds per setup |

Packing reserves a fresh vector, converts ENU doubles to floats, clamps magnitude
to [-30,31] then converts to float, and copies RGB8 and integer animation keys in
source order. Ordinary renderer initialization calls these same private helpers;
the packed temporary still dies before ray initialization. No catalogue loading,
selection, sorting, projection or coordinate transformation is timed here.

Protocol 1 orders packing endpoints as wall-start, thread-start, pack,
`DoNotOptimize`/`ClobberMemory`, thread-end, wall-end. `CLOCK_MONOTONIC` measures
wall time; `CLOCK_THREAD_CPUTIME_ID` measures calling-thread CPU. Clock-read
overhead is retained in this identified protocol. Full packing validation runs
once in an untimed rehearsal per benchmark callback invocation, not in each
measured adaptive iteration. Measured packing retains compiler observability
barriers and destroys the vector after both scoped endpoints. Clock errors,
malformed or reversed endpoints fail the affected repetition with no fallback.
Wall duration must be positive; zero thread CPU at clock resolution remains
valid, with no reciprocal.
Primary normalization uses `raw_packing_thread_cpu_total_seconds/raw_operations`
and `raw_packing_wall_total_seconds/raw_operations`, where raw operations are
iterations*N. Native framework CPU includes loop/cleanup activity and remains
separately identified by `raw_native_cpu_total_seconds`.

GL context creation and prepacking are untimed. Full packing, buffer, attribute
and content validation runs once in untimed preparation/rehearsal per benchmark
callback invocation. Bounded buffer readback occurs only in that rehearsal,
not in measured adaptive iterations. Each iteration drains earlier work with
`glFinish` outside timing, then measures helper return from immediately before
upload and completed return
after a following `glFinish`. Return duration is nonnegative, completed duration
is positive and return<=completed. The completed interval includes the return
interval; do not add them. Manual time uses completed duration. Every measured
setup retains fresh objects, post-endpoint GL error checks, object destruction,
cleanup completion and exception cleanup outside timing. Protocol v1 and
`startup_rehearsals=1` remain unchanged. Native CPU is JSON-only; no scoped CPU
submission or GPU timestamp metric is introduced. This repeated setup reuses
context/driver caches and includes driver allocation/staging/wait; it is not cold application startup, first draw,
physical GPU residency, exclusive PCIe transfer cost or measured bandwidth.

Human output groups both families by first-argument N. CPU instance packing uses
CPU/wall ns/star, stars/s and duration CVs. Instance buffer setup uses a separate
host-wall ms/setup section and duration CVs, never GPU ms/frame. Missing/invalid
metrics stay unavailable, and a failed repetition invalidates its case summary.
No startup case enters a scaling fit or prediction.

Both families require numeric `startup_workload_version=1`, `startup_kind`
(1 packing, 2 GL), `startup_timing_protocol_version=1`, `startup_record_count=N`,
`startup_instance_layout_version=1`, actual `startup_instance_stride_bytes`,
`startup_instance_alignment_bytes`, `startup_enu_offset_bytes`,
`startup_magnitude_offset_bytes`, `startup_colour_offset_bytes`,
`startup_key_offset_bytes`, `startup_payload_bytes=N*stride`,
`startup_wall_clock_id=CLOCK_MONOTONIC` and `startup_rehearsals=1`.
Packing additionally requires `startup_packing_version=1`,
`startup_thread_clock_id=CLOCK_THREAD_CPUTIME_ID` and `operations_per_batch=N`.
GL requires `operations_per_batch=1`, `startup_gl_usage=GL_STATIC_DRAW`,
`startup_completion_method=1` (`glFinish`), `startup_queue_drained=1` and
`startup_fresh_objects=1`. GL raw counters retain
`raw_setup_return_total_seconds`, `raw_setup_completed_total_seconds`,
`raw_setups=iterations`, `raw_operations=iterations` and
`raw_setup_records=iterations*N`. Normalized GL metrics are
`setup_return_seconds_per_setup` and `setup_completed_seconds_per_setup`.

Comparisons match the exact family/count, common CPU/build/fixture/scheduling
identities and complete repetitions plus the above new case identities. Renderer
setup explicitly requires `gpu_backend`, `gl_vendor`, `gl_renderer`, `gl_version`,
`glsl_version` and `glfw_version` despite its `renderer/` prefix. It requires no
replay, shader/probe or GPU timestamp identity. GL provider mismatch does not
invalidate CPU packing. Layout, clock and protocol requirements apply only to
these new families. An old 19-case baseline retains 19 overlaps and 53 metrics;
the two additions initially show new only with six metrics, for 59 total.

Checked serial-peak planning includes fixture, packed CPU records, GL payload and
bounded validation scratch. Payload/planned bytes are not measured RSS, VRAM or
driver traffic. Independent tests cover field conversions/order/clamps, attribute
layout, content and ownership; reporting tests cover scoped normalization,
zero/missing/invalid samples, identity isolation and legacy overlap. Required
execution/evidence must be recorded separately after validation.

M3 attribution remains incomplete. Whole-pass timings, kernel throughput and
changed-appearance sensitivity deltas do not establish exclusive costs for each
production helper. Catalogue I/O/decoding, temporary scene construction, context
creation, shader compile/link, ray initialization, attachment allocation/resize,
first frame, destruction and measured RSS/VRAM remain outside this slice. Real
catalogue and full startup/memory requirements need separate closeout decisions.

## Slice 10 — magnitude, colour and combined star light

This user-approved source addition is local and unmerged. It supplements the
historical suite descriptions above; it does not close M3. Execution, provider
qualification and fresh-process observations must be recorded separately after
integration. This contract makes no claim of measured results or passed checks.

Each selected N adds the following native cases (IDs end in `/manual_time`):

| Human label | Native family | Production calculation / output per evaluation |
| --- | --- | --- |
| Magnitude to flux | `gpu/kernel/magnitude_to_flux/{N}` | `pow(10.0,-0.4*clamp(magnitude,-30.0,30.0))`; one scalar float |
| Colour adjustment | `gpu/kernel/perceived_colour/{N}` | `perceived_colour(catalogue_colour)`; one RGB float triplet |
| Combined star light | `gpu/kernel/vertex_light/{N}` | `(perceived_colour(catalogue_colour*twinkle())*brightness)*magnitude_flux()`; one RGB float triplet |

Colour adjustment includes `1-smoothstep(1,5,magnitude)`, luminance weights
`(0.2126,0.7152,0.0722)` and colour/grey mixing; it excludes twinkle, brightness
and flux scaling. Combined star light includes the existing 24-band per-star
twinkle and both scalings, before projection and rejection. Production uses the
same private GLSL helpers and retains its following horizon/magnitude rejection
and zeroing. The extraction preserves multiplication order and the unique
`catalogue_colour*twinkle()` expression used by the existing variants. Source
bytes change, so semantic/render equivalence is required rather than byte identity.
The combined case exposes compiler/data-dependency interactions that separately
extracted calculations need not preserve.

All 21 legacy cases, identities and default selection remain. There is no profile
selector, extra control, count expansion or new scaling fit. K selected counts
now register **18*K+6 cases** and, at seven repetitions, **126*K+42 measured
repetition records**: **24 cases / 168 records** at the default singleton
N=1 000 000, excluding calibration and aggregates after successful unfiltered
execution. The two fixed shared-frame and four fixed image-grid cases stay fixed.

### Workload and measurement boundary

Use unchanged `kernel_fixture(N)`, including seed, source order and eight boundary
records. Production packing uploads float ENU, magnitude clamped to [-30,31],
linear normalized RGB8 and exact integer keys; do not decode sRGB. The flux helper
separately clamps to [-30,30]. Correctness extremes live in separate small test
fixtures. Defaults remain brightness 14, the existing twinkle settings, fixed
kernel time 17.125 s and exposure 1/30 s. Prepare/upload the shared 24-band frame
outside timing. Every input is evaluated, including faint and below-horizon
records; production rejection is not part of these three kernels.

Rasterizer-discard transform feedback captures one point/evaluation per star.
Each GPU timestamp batch dispatches 16 times at the same fixed clock, for 16N
evaluations, overwriting scalar/RGB feedback each time. This is not the production
multi-clock replay. Retain the existing 64-bit timestamp endpoints, rehearsal,
warmup and completion protocol. Restore brightness and other required uniforms
after feedback relinking, which resets uniforms. Descriptor output multiplicity
and components determine feedback storage rather than assuming projection shape.

Human output retains responsive count grouping, decimal alignment, space-grouped
counts, GPU ns/eval, GPU eval/s, duration CV % and Batch GPU ms. JSON retains full
native IDs, definitions, raw totals, normalization and native CPU observations.
Fixture generation, compilation/linking, allocation/upload, uniform/frame
preparation, references/readback and destruction are untimed. Input fetch, output
writes and dispatch/harness effects remain included. These are harness-inclusive
throughputs, not exclusive production helper latency. Production submits four
vertices per star; multiplication by four or N does not establish a frame-time
prediction. Do not sum/subtract rows to reconstruct a production frame.

### Correctness and numerical qualification

Before and after timing each callback, scan every output component for exact
shape, finiteness and applicable sign/range constraints. Compare at most 256
evenly spaced records, including endpoints, against independent double-precision
expectations starting from actual float-packed values and normalized RGB8.
Cache those expectations and prepare the reference frame once per callback.
No additional N-sized reference cache or N-scaled expensive twinkle reference is
allowed. Finite, in-range unsampled values are not thereby proven equal.
Separate exhaustive correctness fixtures contain at most 128 curated records:
float neighbours of saturation 1/5 and flux clamp -30/30, packing extremes,
black/grey/primary colours, horizon/zenith/below-horizon, integer key high bits,
legal brightness extremes including zero, exposure limits and existing twinkle
witnesses. Tests cover output corruption/NaNs/shape, channel/key/uniform
sensitivity, relink restoration and pre-extraction production equivalence.

Validation protocol 1 is `packed-lighting-sampled256-v1`. Numerical profile 1 is
`lighting-binary32-exp2-log2-qualified-v1`; curated qualification protocol 1 is
`lighting-curated128-v1`. GLSL 3.30 supplies no universal native-pow ULP guarantee.
The declared harness profile chooses the newer GLSL 4.20 section 4.7.1 accuracy
model as a falsifiable qualification target on a GLSL 3.30 provider:
`log2(10)` error <=3 ULP and `exp2(x)` error <=(3+2|x|) ULP. This describes neither
a GLSL 3.30 requirement nor the actual provider's internal lowering. See the
[GLSL 3.30 specification](https://registry.khronos.org/OpenGL/specs/gl/GLSLangSpec.3.30.pdf)
and [GLSL 4.20 specification](https://registry.khronos.org/OpenGL/specs/gl/GLSLangSpec.4.20.pdf).

The reference derives the flux budget before accepting provider observations.
With binary32 epsilon e, `g(n)=ne/(1-ne)`, packed/clamped magnitude m, `t=-0.4m`,
`L=log2(10)` and `dL=3ULP(float(L))`, bound exponent-literal/multiply error by
`dt=|t|g(1)+|m||float(-0.4)+0.4|(1+g(1))`. Then
`ds=dt*L+(|t|+dt)*dL+g(1)(|t|+dt)(L+dL)` and
`E=(3+2(|tL|+ds))*e` give relative flux error
`expm1(ln(2)*ds)*(1+E)+E`. Multiply by ideal positive flux; use no unit-sized
absolute floor that accepts zero near 1e-12. Full scalar scans reject zero.
Colour error propagates normalized input rounding, the smoothstep polynomial,
float luminance coefficients/products/sums and mix rounding at the actual light
scale. Black has zero scale/error. Combined error propagates the existing
input-dependent cosine/tanh twinkle budget, colour error and brightness/flux
products including cross terms; zero brightness requires zero output.

Captured scalar curated tests and callback samples qualify the complete pow
result against this declared profile; they do not establish separate component
library error bounds. Combined samples check propagated composition. Failed
qualification blocks acceptance, without automatically widening bounds. Curated
correctness must pass on each provider accepted for evidence. Sampled callback
qualification is not a proof of every unsampled value or a universal native-math
guarantee. An additional precision profile requires a separate reviewed decision.

### Compatibility and memory

Only the new families require numeric `gpu_light_definition_version=1`,
`gpu_light_workload_version=1`, `gpu_light_measurement_version=1`,
`gpu_light_validation_version=1` and `gpu_light_output_components=1` (flux) or
`3` (colour/combined). Require kind 5/6/7 and the respective flag
`gpu_magnitude_to_flux`, `gpu_perceived_colour` or `gpu_vertex_light` equal to 1;
other lighting flags must be absent or zero. New rows retain N submitted stars,
16 dispatches, 16N operations/evaluations, `gpu_light_reference_samples=min(N,256)`
and `gpu_light_full_scan_components=N*components`.

Require `gpu_light_fixture_version=1`, `gpu_light_settings_version=1`,
`gpu_light_frame_version=1`, `gpu_light_fixed_time_seconds=17.125`,
`gpu_light_exposure_seconds=1/30`, actual `gpu_light_brightness`,
`gpu_light_twinkle_strength`, `gpu_light_twinkle_zenith_fraction` and
`gpu_light_twinkle_colour_delay`. Numerical/qualification identity uses
`gpu_light_numerical_profile_version=1`, `gpu_light_pow_qualification_version=1`
and `gpu_light_correctness_qualified=1`; the last flag denotes successful
before/after callback checks, with the sampling limits above. Common
fixture/seed, settings/timer, provider/build/scheduling and complete-repetition
identities still apply. Missing or changed identity suppresses only affected
cases. Source/build implementation fingerprints may differ. Do not globally
version legacy cases because helper source bytes changed: a 21-case baseline
retains all 21 overlaps and sees three new-only rows; matched 24-case reports
compare all 24 cases (65 metrics).

Checked serial-peak planning retains API/integer limits and the conservative
projection bound: 24 floats per star in each of feedback and readback, covering
the new scalar/RGB requirements of 1 or 3 each. Both serial-peak alternatives
also include `sizeof(optional<LightingReference>)` as bounded scratch. No
additional N-sized fixture/cache is introduced. Planned bytes are not observed
RSS, VRAM or transfer traffic. M3 still needs reviewed attribution/closeout
choices for remaining profile math, blending/overlap, HDR/tone/sRGB conversion,
selection/startup/real-catalogue coverage and reproducibility. Future algorithms,
new models, profiler/history expansion and publication are outside this slice.

## Linked stars-only selection and rendering contract

The linked workload's logical task is `stars/selection_to_render/v1`, scenario
**Stars only**. One `owned/star_replay/{N}` family uses manual time and one fixed
native iteration per repetition. Google Benchmark adds the scheduling suffix
`/iterations:1/manual_time`; the canonical raw workload ID omits
`/iterations:1`. Repetitions use the existing global control, default seven.
Fixture creation is lazy, once per selected count in a preparation child, and
never runs during listing. Each reported repetition then uses two serial fresh
executed workers: timing and a separate matched memory replay. The actual
selection output K is the renderer input; N remains the loaded catalogue count.

The production `prepare_above_horizon_stars()` helper includes reserve, ICRS/ENU
conversion, exact horizon filtering, animation-key construction and appending.
Its scoped monotonic wall and calling-thread CPU intervals end before catalogue
release. The first rendering interval includes offscreen context creation,
ordinary initialization/packing/upload/resize, rendering and completion wait.
Selection-to-first-frame is independently measured across both stages and
catalogue release. A 16-clock warm replay precedes 16 individually completed
frames; one repetition contributes their mean. The 112 frames from seven workers
are not 112 independent repetitions. Parent native CPU remains harness CPU,
separate from scoped child selection CPU. This is current-cache offscreen
completion latency, excluding presentation/events/UI/sleep, catalogue decoding,
correctness readback, encoding and destruction; it is not displayed FPS.

`msc_owned_workloads.observations` retains canonical case/repetition IDs and both
worker records, including raw frame intervals, effective settings, input CRC32
and observed file length, sampler timestamps, boundary checkpoints, availability
reasons and representation ledgers. Existing native JSON keys remain available.
The data ledger distinguishes observed encoded bytes (header included in
bytes/loaded-star), actual sizeof/alignment, logical/reserved vector storage,
packed-host capacity, requested upload and declared attachment payload. These
are separate storage facts, not an RSS sum. K=0 has no per-retained ratio.

Memory workers establish their own pre-load baseline and reset Linux VmHWM with
`clear_refs=5`; an unavailable reset/read leaves the scoped peak unavailable.
Boundary `smaps_rollup:Rss` checkpoints cover baseline, loaded catalogue, selected
catalogue-plus-scene, catalogue release, context, ready and steady replay.
A separate bounded 10 ms `status:VmRSS` sampler records actual timestamps/counts,
gaps, truncation and sampled maximum. Checkpoints/sampling do not establish
stage peaks. Process RSS includes resident library/allocator/host-driver mappings
and does not establish exclusive allocation cost or VRAM. See the kernel's
[proc accounting documentation](https://docs.kernel.org/filesystems/proc.html)
and [resource-usage inheritance semantics](https://man7.org/linux/man-pages/man2/getrusage.2.html).

Owned comparison requires complete native repetitions and paired raw evidence,
matching N, logical task/scenario, exact input CRC32/bytes, settings/clocks,
quality/measurement protocol, build and environment. It verifies numeric
identities, raw means and memory availability. Layout, capacity and payload
changes remain comparable outcomes; implementation/source provenance is
separate. Missing memory is unavailable, including against older reports;
historical RAM is never inferred. The legacy 24 retain their identities and
24 overlaps/65 metrics, with this family new-only against such a baseline.
No owned fit, extrapolation or prediction is introduced.

At slice 11 acceptance, C selected counts registered `19C+6` cases. At seven repetitions this
means 25 cases/175 timed records plus seven separate memory records for one
count, or 63 cases/441 timed records plus 21 memory records for three counts.
The explicit acceptance sweep is 250000, 1000000 and 4000000 under the same
settings; automatic count selection remains the single reference. Checked
serial planning includes the linked fixture/worker peak, bounded telemetry and
IPC. Planned bytes are not measured RSS or an OOM guarantee. Human output groups
ascending N with K and presents Selection, Rendering, Selection to first frame,
and RAM/data size with repetition medians, CVs and observed ranges.

The owned fixed protocol requires effective native minimum warmup time zero
(the default). Positive `--benchmark_min_warmup_time` rejects only the owned
case before fixture preparation: the pinned framework otherwise performs extra
unreported callback invocations even with fixed iterations. Legacy families
retain their native warmup behavior. Actual child GL/provider environment is
retained in raw records and merged into parent context for owned-only filters.


## Slice 12 — experiment settings and readable results

`msc_bench` runs normal selection, rendering and component cases together.
The default renderer has four streaks. `--benchmark_experiments=LIST` and the
optional `[benchmarks].experiments` array add selected changes in render
conditions to that invocation. Empty or absent configuration leaves those
experiments off. The list includes alternate streak counts and the existing
concentration, magnitude, resolution, twinkle and shape cases. See the
[options and example](../../CONTRIBUTING.md#rendering-benchmarks) for the values.
The benchmark list and execution use the same registration policy. Custom ray
counts exercise the production pass. The isolated grid reference keeps its
qualified 4-, 12- and 24-streak cases.

Without experiments, C requested sizes register `11C+4` ordinary cases.
One size at seven repetitions gives 105 timing records and seven separate
memory replays. With the previous 12- and 24-streak cases and all six other
conditions enabled, one size registers the previous 25 cases. Native case
identities and measurement boundaries retain their original meaning.

The linked report uses explicit units and statistic headers, responsive
tables, and right-aligned grouped values. Observed process RAM and declared
data footprint appear separately. Compatible baseline changes use the
existing percentage and colour policy. The report points to `msc_bench legend`
for case, metric, and comparison definitions. The full selection pass is
the primary evidence for selection changes. Component throughput and total
rendering provide supporting context.

## Slice 13 — fixed coordinate workload and compact footprint

The ordinary suite registers `10C+5` cases for C scene counts. ICRS-to-ENU runs
once per invocation on a deterministic batch of up to 1 000 000 conversions,
independent of the chosen scene counts. The explicit memory budget can reduce
this batch. The case retains its native name at the matching batch size.
The default remains 15 cases and seven repetitions. Enabling all earlier
experiments registers `18C+7` cases. The linked replay and instance packing,
buffer setup, rendering and count-dependent diagnostics run at each requested
scene count. Packing allocates and converts the entire submitted list, so
scene size is part of that measurement.

The console lists declared input file length, scene reservation, upload payload
and their ratios once per count. Timing and observed process RAM retain
repetition statistics. Raw reports preserve paired memory observations and all
footprint records. The optional hosted CPU report validates the one-million
coordinate case and both shared scintillation cases at seven repetitions.
Retained four-case reports can still be read using their original case set.

## Engineering closeout

The accepted baseline is the ordinary stars-only production path on a
deterministic catalogue. The linked replay measures the complete horizon scan,
the first and warmed frames using its actual survivors, scoped process RAM and
the explicit data footprint. The 250 000, 1 000 000 and 4 000 000 loaded-star
sweep establishes the current count response. It preserves the selection and
rendering correctness checks, raw repetition pairs, and matched workload
identity. The independent pass measurements supply renderer context.

The closeout does not require the proposed same-scene timestamp probe or the
broader serialized-report audit. Real-catalogue coverage and cases for new
algorithms can use controlled workloads when those features are evaluated.
The [M3 closeout card](https://github.com/users/bymedeu/projects/5?pane=issue&itemId=336955538)
records reviewed evidence and the local integration state.
