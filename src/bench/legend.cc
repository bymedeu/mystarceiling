#include "bench/legend.hh"

#include <string>

namespace msc::bench
{
    namespace
    {
        std::string statistics()
        {
            return R"(MSC benchmark legend

Reading the tables
  Component rows are individual benchmark cases. Fixed workloads appear once
  per suite; count-based cases appear for each selected N. Stars only is one
  linked case per count, with rows for phases, RAM checkpoints and data sizes.
  Median is the middle repetition value (mean of the middle two for even
  counts). Min and Max are the observed endpoints. CV % is relative variation
  across repetitions: 100 * sample standard deviation / arithmetic mean.
  Timing is duration per unit of work. Throughput is work per second and is
  computed for each repetition before its own median. Default: 7 repetitions.
  -- means unavailable: missing/invalid data, failed repetition, undefined CV
  (one sample or zero mean), or a zero duration that cannot define a rate.

CPU preparation
  ICRS to ENU converts a fixed batch of star coordinates once per invocation.
  The batch is independent of scene sizes and defaults to 1 000 000 conversions,
  capped by the memory budget. Prepare twinkle 1/30 s and Prepare twinkle 1/60 s
  prepare shared waves with exposure in seconds (s).
  CPU ns/op and Elapsed ns/op: median normalized duration, 3 decimal places;
  CPU uses benchmark CPU time, Elapsed uses wall time. One operation is one
  coordinate conversion or one shared scintillation frame preparation.
  CPU ops/s and Elapsed ops/s: median of each repetition's reciprocal duration,
  displayed with fractional operations/second and space-grouped thousands.
  Rates are computed before taking their own median; inverting the median
  duration can give a different result. CPU time CV % and Elapsed time CV %
  use the corresponding durations. GPU time CV % also uses durations.
  Each component repetition summarizes its timed batches.
  Zero GPU pass durations may reflect timer resolution; they are not fitted.
  Any failed repetition invalidates that case's summary and causes nonzero exit.

)";
        }

        std::string rendering()
        {
            return R"(Normal rendering
  Normal render uses the ordinary star appearance with four light streaks.
  Overall timing and Stage timings are separate tables: their columns differ.
  Total render: outer GPU timestamp interval divided by actual frame count.
  The original baseline shows ms/frame and CPU submission us/frame: host wall
  time around render calls. GPU elapsed and submission overlap; do not add them.
  Instrumented rows show three ms/frame columns:
    Total render | Star rendering | Final image conversion
  Star rendering draws stellar light into an offscreen HDR accumulation buffer.
  Final image conversion reads that buffer, applies tone mapping and sRGB
  encoding, and writes the final image. It is not Qt UI, a window swap or
  presentation timing. No achieved display FPS is measured.
  Total render (formerly Full) need not equal the two pass intervals added:
  inter-frame gaps, setup/validation commands and timestamp instrumentation
  have different boundaries. Elapsed GPU time can include submission starvation;
  it is not isolated shader busy time. Probes can perturb the measurements.

)";
        }

        std::string experiments()
        {
            return R"(Rendering experiments (optional stage timings)
  12 light streaks and 24 light streaks are examples of changed star profiles.
  Rays are one-sided elongated light spokes in the image, not light paths:
  4 rays = 4 spokes (a cross has 4 arms). The default 4% ray light fraction
  is split among normalized ray weights. 12/24 changes profile count, not
  3/6 times the ray flux; fraction settings are unchanged.
  Twinkle off uses unit gain, disabling brightness twinkle.
  Uniform star shape uses constant full-quad density; Uniform + twinkle off
  combines that shape with unit gain. These change appearance and measure
  whole-render sensitivity, not additive helper costs.
  Ray arguments 12/24 retain separate identities from the four-ray reference.
  Flat-profile native cases use density 1/(4*support_radius^2), with production
  or unit-gain vertex light. Compare matched production pass cases.
  Concentrated positions compress selected central-star angles, preserving
  radius and source attributes. Magnitude limit 2.5 changes only the cutoff;
  1920x1080 changes only attachment dimensions with pixel-sized profiles fixed.
  These three conditions reuse the existing normal four-ray pass reference,
  production shaders, 16 replay clocks and 50 timestamp markers per batch.
  They report the same three GPU stage metrics, without CPU submission timing.
  Counts distinguish submitted, joint horizon/magnitude eligibility, and CPU
  geometric estimates. JSON-only 40x40-pixel centre tile occupancy estimates
  concentration, not measured fragments or hardware overdraw.
  These are bounded synthetic sensitivities, not real-catalogue cluster evidence.
  The artistic profile defaults to 4 rays; internal settings support 3..24.
  It is not a calibrated diffraction model.

)";
        }

        std::string kernels()
        {
            return R"(GPU calculation throughput (isolated kernels)
  GPU kernels use ns/evaluation and evaluations/s, not CPU ns/op or FPS.
  Project + reject measures projection and shader rejection; Per-star twinkle
  measures per-star brightness gain. Core + halo 1280x720 and
  4 streak sum 1280x720 are the normal fixed image-grid calculations.
  Projection/shader rejection captures four vertices per submitted star;
  twinkle captures one 24-wave RGB gain per star. Fixed 1280x720 kernels
  evaluate core/halo Gaussian contributions or a ray sum per grid point.
  An opted-in ray count adds its own streak sum kernel.
  Their GPU timestamp intervals include input/output and harness overhead;
  these are throughput measurements, not exclusive production helper latency.
  Kernel sizes/samples stay in JSON; current count-fit models exclude kernels.
  Compare baseline and instrumented production cases with matching N/settings.

)";
        }

        std::string lighting()
        {
            return R"(GPU star lighting (isolated kernels)
  Magnitude to flux: gpu/kernel/magnitude_to_flux/{N}/manual_time
    pow(10.0,-0.4*clamp(magnitude,-30.0,30.0)); one scalar float per star.
  Colour adjustment: gpu/kernel/perceived_colour/{N}/manual_time
    perceived_colour(catalogue_colour); one RGB triplet per star. Includes
    1-smoothstep(1,5,magnitude), luminance weights (0.2126,0.7152,0.0722)
    and colour/grey mixing; excludes twinkle, brightness and flux scaling.
  Combined star light: gpu/kernel/vertex_light/{N}/manual_time
    (perceived_colour(catalogue_colour*twinkle())*brightness)*magnitude_flux();
    one RGB triplet per star, including the existing 24-band per-star twinkle.
  Shared production helpers measure lighting before projection/rejection.
  All N inputs, including faint and below-horizon records, are evaluated.
  Fixture/order/seed and eight boundary records stay unchanged. Packed ENU and
  magnitude are floats (packing clamp [-30,31]); normalized RGB8 is linear,
  without sRGB decoding. The flux helper separately clamps to [-30,30].
  Brightness defaults to 14; fixed clock 17.125 s, exposure 1/30 s. The shared
  24-band frame is prepared/uploaded outside timing. All 16 dispatches reuse
  that clock, overwriting scalar/RGB feedback: 16N evaluations per batch.
  GPU ns/eval, GPU eval/s, GPU time CV % and Batch GPU ms retain kernel units.
  Input fetch, output writes and dispatch/harness effects remain timed.
  Fixture/compile/link/allocation/upload/uniforms/reference/readback/destruction
  are untimed. Native CPU observations and raw totals remain separate in JSON.
  Production submits four vertices per star; these kernels evaluate once.
  Multiplying by four or N does not predict production-frame time. Do not sum
  or subtract rows to reconstruct a frame or exclusive helper latency.
  Before/after checks scan all components for shape/finiteness/range and compare
  <=256 evenly spaced cached references, including endpoints. Finite unsampled
  equality is not proven. Separate <=128-record curated correctness tests cover
  numerical boundaries. Native-pow accuracy uses an explicit qualified profile,
  not a universal GLSL guarantee; failed qualification blocks acceptance.
  New-only numeric definition/workload/measurement/validation versions and
  output components (1 or 3), fixture/settings/frame/pow/correctness identities
  gate comparisons. Source implementation fingerprints may differ. Legacy
  identities retain all 21 overlaps; additions are three new-only rows against
  a 21-case baseline. Two matched 24-case reports compare every row.

)";
        }

        std::string startup()
        {
            return R"(CPU instance packing / Instance buffer setup (host wall time)
  Pack instances allocates and packs N stars in source order using the ordinary
  renderer helper: ENU float conversion, magnitude clamp, RGB8 and integer keys.
  CPU ns/star and Wall ns/star use scoped calling-thread CPU and monotonic wall
  totals divided by iterations*N. CPU stars/s and Wall stars/s take each
  repetition's reciprocal first; CVs describe durations. Zero CPU duration is
  valid at clock resolution; its reciprocal and zero-mean CV are unavailable.
  Native framework CPU includes loop/cleanup and is a separate JSON observation.
  Protocol 1: wall-start, thread-start, pack, compiler barriers, thread-end,
  wall-end. Clock reads are included; consume/validate/free occurs outside.
  Instance buffer setup reports Return wall ms/setup and Completed wall ms/setup
  with duration CVs, not GPU ms/frame. One iteration creates a fresh VAO/VBO,
  uploads prepacked records with GL_STATIC_DRAW and configures attributes.
  Context/prepacking and glFinish queue drain are untimed. The completed host
  interval includes helper return and a following glFinish; do not add them.
  Checks/destruction/cleanup completion are untimed; both families rehearse once.
  Context/driver caches are reused. This includes allocation/staging/wait, not
  cold startup, physical residency or exclusive PCIe transfer/bandwidth.
  JSON retains raw totals, setup/record counts, clocks, protocol and layout.
  Renderer setup comparisons require GL provider/context identities without
  timestamp/replay/shader identities; CPU packing needs no GL provider match.
  Layout/clock/protocol identities apply only to these new families. An old
  19-case report retains 19 overlaps/53 metrics, plus 2 new-only cases/6 metrics.
  Neither family has a scaling fit. M3 attribution remains incomplete: whole
  passes, kernels and sensitivities are not exclusive costs of every helper.

)";
        }

        std::string owned()
        {
            return R"(Stars only: linked owned workload
  owned/star_replay/{N}/iterations:1/manual_time is one fixed iteration per
  global repetition (default seven); no adaptive preparation calibration.
  Positive native min_warmup_time rejects this case before fixture preparation;
  use zero (default). Other families retain their native scheduling controls.
  Canonical workload ID is owned/star_replay/{N}/manual_time.
  N is the number of loaded catalogue stars. K is the CPU selector's
  above-horizon output submitted to the renderer. Shader rejection can still
  reduce the stars contributing pixels. Ordinary rendering uses 1280x720.
  Selection (ms) includes reserve/convert/filter/key/append. Calling-thread
  CPU excludes the parent harness. Prepare + first completed frame (ms)
  includes context creation, renderer setup and one completed frame.
  Selection to first frame (ms) measures the full elapsed interval from
  before selection through first completion, including catalogue release.
  Completed warm frames (ms/frame) includes render and completion.
  Each fresh worker loads the exact N-record file before timing. One untimed
  16-clock warm replay precedes 16 individually completed timed frames; each
  repetition contributes one frame mean, not 16 independent repetitions.
  Context creation follows selection and catalogue release. Excludes decoding,
  swap/events/UI/sleep, readback/validation, encoding and destruction. Offscreen
  current-cache completion latency is not displayed FPS or exclusive GPU time.

)";
        }

        std::string owned_memory()
        {
            return R"(Observed process RAM
  Separate fresh memory workers replay the same linked workload, one per
  timing repetition. RSS (resident set size) is process RAM in MiB, including
  process, library, allocator and host-driver mappings. It excludes GPU VRAM.
  Before loading: worker RSS before reading the catalogue.
  Catalogue loaded: decoded catalogue in memory before selection.
  After selection: decoded catalogue and selected output coexist.
  First frame ready: catalogue released, renderer initialized, frame completed.
  After warmed frames: after warm-up and all 16 completed replay frames.
  Peak during replay: scoped VmHWM from before load through warmed frames,
  after Linux clear_refs=5 reset. Failed reset or read gives unavailable peak.
  Boundary smaps_rollup and bounded 10 ms VmRSS polling are separate evidence.
  Polling can miss peaks. Each row describes the same linked case.

)";
        }

        std::string owned_footprint()
        {
            return R"(Declared data footprint
  Input file (bytes) is the encoded file length including its header.
  Reserved scene capacity (MiB) is vector capacity times element size,
  including unused slots. Requested upload payload (MiB) is the renderer's
  explicit upload size. It does not measure driver allocations or residency.
  Bytes/loaded star divides input file bytes or reserved capacity by N.
  Bytes/retained star divides reserved capacity or upload payload by K.
  Per-retained ratios are unavailable if K is zero. The console lists each
  footprint value per count. Observed process RAM and timing show repetition
  statistics. JSON retains every raw footprint observation.
  msc_owned_workloads retains paired IDs, all 16 frames, samplers/checkpoints,
  logical/reserved vector sizes, packed-host capacity, attachment payload,
  input CRC32/observed bytes and every effective setting.
  Task stars/selection_to_render/v1, scenario Stars only and logical input,
  clock/output-quality/measurement/environment gate owned comparisons at same N.
  Implementation/source/layout provenance is separate; changed representation
  is an outcome. No fit or extrapolation; no historical RAM is invented.

)";
        }

        std::string scintillation()
        {
            return R"(Scintillation: 24 shared waves
  Preparation computes 24 frequency bands once per animation frame, not once
  per star. Think of 24 waves whose contributions are combined for twinkle:
    frequency (Hz) = oscillation speed, cycles per second;
    phase (cycles) = current position within a wave's cycle;
    amplitude = that wave's signed contribution strength after exposure averaging.
  The frame holds phase, averaged amplitude and frequency for each band.
  For one colour channel at one instant, three example waves might contribute
  +0.08, -0.03 and +0.01: together they give +0.06. Their values change with time.
  MSC sums 24 such contributions before the bounded brightness response.
  A band represents a range of flicker speeds, not a separate star.
  Longer exposures average over more of each wave and can attenuate it; signed
  coefficients preserve that averaging. Per-star deterministic phase offsets,
  elevation and colour delays are applied separately by the stellar-light path.
  1/30 s and 1/60 s describe exposure intervals, not achieved FPS. Each timed
  CPU batch prepares 256 frames. This is an artistic model, not calibrated
  atmospheric turbulence or an astronomical observation.

)";
        }

        std::string suite()
        {
            return R"(Ordinary cases and opt-in experiments
  With C selected counts the ordinary suite has 10*C+5 cases (15 for one
  count). Coordinate conversion, two scintillation exposures, core + halo and
  the four-streak sum are fixed. Other ordinary cases run once per count.
  --benchmark_experiments=LIST adds comma-separated experiments:
    rays:N, concentrated, magnitude-2.5, resolution-1920x1080, twinkle-off,
    uniform-shape, uniform-shape-twinkle-off
  Each rays:N adds production stage timing per selected count. The 12- and
  24-streak options also add their qualified fixed-grid kernel. Select 3..24
  streaks, except 4, which is already in the ordinary suite.
  Other tokens each add one stage timing per count. In [benchmarks],
  experiments is a string array and defaults to []. An explicit CLI list
  replaces it. Use --benchmark_experiments=none or an empty list to clear it.
  Choosing all six named conditions and rays:12,rays:24 registers 18*C+7
  cases (25 for one count).
  At seven repetitions, one count gives 105 ordinary timing records or 175
  with the legacy set, plus 7 paired memory records in either suite.
  These totals assume successful unfiltered runs and exclude aggregates.

)";
        }

        std::string scaling()
        {
            return R"(Counts, scaling and estimates
  --benchmark_reference=N chooses the human comparison count (default 1000000).
  --benchmark_counts=auto (also TOML counts=[]) selects only the reference N.
  --benchmark_counts=N,N,... chooses explicit positive decimal counts; without
  an explicit reference, the first listed count becomes the reference.
  --benchmark_memory_budget_mib=N defaults to 2048 MiB (1 MiB = 1048576 bytes).
  The budget covers checked planned explicit CPU/GPU buffers for one case,
  not measured peak RSS or total driver VRAM. Every selected count must fit.
  Human output groups every selected size in ascending order with space-grouped
  counts; fixed workloads appear once. Short names retain full native JSON IDs.
  JSON retains every native case, repetition and aggregate.
  Fits keep ray, shader/probe, timing and scheduling identities separate.
  Startup and Concentrated positions, Magnitude limit 2.5 and 1920x1080 have
  no fitted models or predictions; count grouping still uses their first argument N.
  GPU models describe seconds/frame. Nonnegative affine models describe whole
  render and star drawing costs. Final image conversion and host submission may
  use constant models. These summarize
  observations, not Big-O proofs or isolated shader costs.
  Validation needs >=4 distinct sizes and >=2 finite positive repetitions/size;
  leave-one-size-out prediction error must be <=10%. Failed source cases,
  insufficient data or poor validation make a model unavailable, with a reason.
  --benchmark_predict=N requests a separate Estimated times table and JSON
  prediction fields. Measurements are never replaced with estimates.
  Estimates stay inside the measured range unless --benchmark_allow_extrapolation
  is explicitly enabled. Extrapolated estimates are labelled; unavailable fits
  or predictions have reasons. No invented measured rows or confidence intervals.
  The JSON msc_scaling object retains options, coefficients, units, source sizes,
  validation errors, range and prediction status even without a prediction request.

)";
        }

        std::string usage()
        {
            return R"(Invocation and comparison
  --help lists options; msc_bench legend prints this reference without config, fixtures,
  framework initialization, GL or output files. Legend accepts no other arguments.
  --benchmark_list_tests=true lists selected native cases without executing them.
  --benchmark_filter selects families/native arguments; --benchmark_min_time and
  --benchmark_repetitions control scheduling. --benchmark_format selects console,
  json or both; --benchmark_out is stdout or a literal JSON filename. A sole none
  format or none destination disables work. Diagnostic/progress output is stderr.
  Fully explicit run controls bypass configuration. CLI > corresponding Google
  Benchmark environment > consumed TOML; repetitions default to 7, minimum 1.
  Otherwise consumed [benchmarks] defaults must exist with correct types.
  --config FILE chooses that source; CLI overrides are not saved to it.
  Interactive progress [ordinal/total; done] counts native cases, not repetitions
  or successful cases. Elapsed progress includes setup, warmup and calibration;
  elapsed stays in decimal seconds (for example 130.0s), with no bar or ETA.
  No timing percentage is inferred. Pipes receive bounded start/end lines.
  Human results are always coloured; JSON and informational output stay plain.
  --benchmark_console_width=N sets columns; 0 means auto (terminal, COLUMNS,
  then 80). TOML benchmarks.console_width is optional and defaults to auto.
  Narrow screens use compact metric blocks without losing units or statistics.
  Groups distinguish CPU preparation, normal rendering, rendering experiments
  and isolated GPU calculation throughput; unknown families use Other workloads.
)";
        }

        std::string comparison_help()
        {
            return R"(Comparison
  --benchmark_compare=OLD.json reads an immutable baseline before preparation.
  --benchmark_compare_threshold_percent=N overrides the configured 2% neutral band.
  An absent baseline skips comparison and runs normally. An existing unreadable
  or malformed baseline remains an error. Output must not alias an existing
  baseline, including symlinks or hard links.
  Comparable cells show value (+X.X%): 100*(new/old-1), from unrounded medians.
  Green is better, red worse, white within the inclusive neutral band (default 2%).
  Beyond that band, >2..5 light, >5..15 medium and >15 strong indicate magnitude.
  These are observed practical bands, not statistical significance or a CI gate.
  Missing/incompatible metadata, failed/partial/duplicate cases and undefined
  zero ratios have reasons without delta colours. Older baselines may lack
  compatible linked RAM evidence. One repetition lacks variability.
  Source revisions may differ; workload, scheduling, build and hardware must match.
  Compare matched workload/build/provider identities and repeated observations.
  New conditions require per-case condition, transformation, effective settings
  and diagnostic identities, plus the existing fixture/seed, replay and probes.
  Missing/changed fields suppress only affected cases; legacy cases do not
  acquire these new requirements. A newly added condition is new only, with
  no performance delta against the reference condition.
  Lower duration and higher throughput indicate faster observations; CV describes
  variation, not improvement. CPU CI history keeps fixed reference observations
  across versions; its rate CVs differ from console duration CVs. See
  docs/benchmarks/README.md for history cohorts, artifacts and comparison limits.
  Full units, workload boundaries and reproduction: CONTRIBUTING.md and
  docs/milestones/m3-benchmarking.md. Use optimized builds for performance evidence.
)";
        }
    } // namespace

    std::string benchmark_legend()
    {
        return statistics() + rendering() + experiments() + kernels() +
            lighting() + startup() + owned() + owned_memory() +
            owned_footprint() + scintillation() + suite() + scaling() +
            usage() + comparison_help();
    }
} // namespace msc::bench
