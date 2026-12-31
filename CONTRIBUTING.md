# Contributing

Use a topic branch, Conventional Commits and a PR with a conventional title.
Review contracts, ownership, numerical assumptions and intent. Do not compress
code, suppress findings or exclude legacy code to satisfy metrics.

Use GCC 16.2.x with C++26, CMake 4.4.4, clang-format 23.1.1, Lizard 1.24.2 and
cppcheck 2.22.0 (official revision `a436ca35ed1887bee789765122b65ed2d7a7e045`).
Conan 2.33.0 manages CLI11 2.7.2, toml++ 3.4.0, GTest 1.18.0,
zlib 1.3.2, spdlog 1.17.0, its required fmt 12.1.0 and Google Benchmark 1.10.0 and nlohmann JSON 3.12.0. The manifest and
`conan.lock` pin versions and recipe revisions. `profiles/gcc16` explicitly uses
Linux x86_64, GCC 16, GNU C++26, `libstdc++11` and Debug, for both host and build.
Use the matching GCC installation on PATH; first-party reflection retains
`-freflection`. Do not substitute libc++ for GCC's libstdc++ ABI setting.

Keep system OpenGL and window-system development prerequisites: X11 (Xrandr,
Xinerama, Xcursor, Xi), Wayland, xkbcommon and wayland-protocols, plus pkg-config.
Install the system IANA timezone data (`tzdata`) for named-zone viewer input
and the daylight-saving regression tests.
Two pinned FetchContent exceptions preserve the renderer: GLFW 3.5.1
(`d9d6f0f1f967807ffade6598ea9a631ebaf37a56`) is newer than the
[available ConanCenter recipe](https://github.com/conan-io/conan-center-index/blob/master/recipes/glfw/config.yml);
GLAD 2.0.8 (`73db193f853e2ee079bf3ca8a64aa2eaf6459043`) keeps reproducible
GL 3.3 core, no extensions and no loader/debug wrappers. Its
[Conan recipe](https://github.com/conan-io/conan-center-index/blob/master/recipes/glad/2.x/conanfile.py)
forces debug wrappers in Debug builds. GLFW retains both X11 and Wayland.
GLAD needs Python with Jinja2 3.1.6 and MarkupSafe 3.0.3.
CLI11 handles parsing; toml++ handles strict launch configuration through its
packaged public single header. Vendor tests/examples remain off.

Install tools into a venv, then use direct Conan/CMake commands (no global pip):

```sh
python3 -m venv .quality-venv
. .quality-venv/bin/activate
pip install conan==2.33.0 cmake==4.4.4 clang-format==23.1.1 lizard==1.24.2 Jinja2==3.1.6 MarkupSafe==3.0.3 pathspec==1.1.1 Pygments==2.21.0 gcovr==8.7
export CONAN_HOME="$PWD/.conan2"
conan install . -pr:h ./profiles/gcc16 -pr:b ./profiles/gcc16 -of build/conan --build=missing
cmake -S . -B build/quality -DCMAKE_TOOLCHAIN_FILE="$PWD/build/conan/conan_toolchain.cmake" -DCMAKE_BUILD_TYPE=Debug -DMSC_WARNINGS_AS_ERRORS=ON -DMSC_ENABLE_SANITIZERS=OFF -DMSC_ENABLE_TESTS=ON -DMSC_ENABLE_BENCHMARKS=ON -DMSC_ENABLE_OPENGL_TESTS=ON -DPython_EXECUTABLE="$VIRTUAL_ENV/bin/python"
cmake --build build/quality --parallel 2
EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 ctest --test-dir build/quality --output-on-failure --no-tests=error
python -m unittest discover -s tools -p 'test_*.py'
cmake -S . -B build/quality-sanitizers -DCMAKE_TOOLCHAIN_FILE="$PWD/build/conan/conan_toolchain.cmake" -DCMAKE_BUILD_TYPE=Debug -DMSC_ENABLE_SANITIZERS=ON -DMSC_WARNINGS_AS_ERRORS=OFF -DMSC_ENABLE_TESTS=ON -DMSC_ENABLE_BENCHMARKS=ON -DMSC_ENABLE_OPENGL_TESTS=ON -DPython_EXECUTABLE="$VIRTUAL_ENV/bin/python"
cmake --build build/quality-sanitizers --parallel 2
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 ctest --test-dir build/quality-sanitizers --output-on-failure --no-tests=error
```

Conan automatically consumes `conan.lock`. Refresh deliberately with
`conan lock create . -pr:h ./profiles/gcc16 -pr:b ./profiles/gcc16 --lockfile="" --lockfile-out=conan.lock`,
then review revisions and rebuild. For an existing system-package build, clear
its old package lookup cache once with `cmake --fresh` and the same configuration
arguments. The ordinary `build` directory can use the same toolchain/settings as
`build/quality`.

Offline, retain `.conan2` and rerun the install with `--no-remote --build=never`.
Cache both pinned renderer source checkouts too; configure with
`-DFETCHCONTENT_SOURCE_DIR_GLFW=/absolute/cache/glfw-src`
`-DFETCHCONTENT_SOURCE_DIR_GLAD=/absolute/cache/glad-src`
`-DFETCHCONTENT_FULLY_DISCONNECTED=ON`. This also works with a fresh CMake cache;
Conan's binary cache alone does not contain these two source exceptions.
See the [standard Conan flow](https://docs.conan.io/2/tutorial/consuming_packages/build_simple_cmake_project.html).

Use separate ordinary and sanitized build directories. Sanitizers apply to all
first-party C++ targets; findings are fatal. The ordinary build requires no
warnings. GCC sanitizer warning false positives are handled by keeping `-Werror`
in the ordinary build only. Vendor targets receive neither project policy.

Analyze source/test files, including untracked additions, directly:

```sh
git ls-files --cached --others --exclude-standard -z -- '*.c' '*.cc' '*.cpp' '*.cxx' '*.h' '*.hh' '*.hpp' '*.hxx' '*.py' | xargs -0 -r lizard -L40 -C10
git ls-files --cached --others --exclude-standard -z -- '*.c' '*.cc' '*.cpp' '*.cxx' | xargs -0 -r cppcheck --std=c++26 --language=c++ --enable=warning,style,performance,portability --error-exitcode=1 -Iinclude -Isrc
git ls-files --cached --others --exclude-standard -z -- '*.c' '*.cc' '*.cpp' '*.cxx' '*.h' '*.hh' '*.hpp' '*.hxx' | xargs -0 -r clang-format --dry-run --Werror
```

Lizard limits physical function length (including comments/blanks) to 40 and CCN
to 10, including Python. Cppcheck analyzes source and test translation units with
project includes; included headers get their real usage context. It does not
replace GCC compilation. Clang-tidy remains local: use `clang-tidy <source.cpp>
-p build/quality --warnings-as-errors='*'` for each first-party translation unit.
When Clang rejects GCC's `-freflection` option, use a temporary copy of the compile
database with only that option removed. Keep the production GCC flags and all
configured source diagnostics unchanged.

Use the [shared language hooks](https://github.com/bymedeu/config/tree/main/git)
and their documented explicit tool installation and global activation. MSC needs
no project hook adapter. Shared defaults select languages: clang-format and Ruff
format before commits, cppcheck, Lizard and Ruff check before pushes. Formatting
preserves unstaged work; review formatter changes and re-stage deliberately.
Hooks run no project build or sanitizer suite. Native hooks remain chained.
Check activation with `git config --show-origin --get core.hooksPath`.

For MSC's include context, copy the shared default YAML to a local profile outside
this repository and select it with `git config --local quality.config /path/to/msc.yaml`.
Set cppcheck's entry to the direct command above and its `files` to
`\.(c|cc|cpp|cxx)$`; headers are analyzed through their source/test consumers.
Use `ruff check --isolated --select E4,E7,E9,F` for syntax, imports and undefined
names, and `ruff format --isolated`. Keep the default Lizard and clang-format
entries. No MSC adapter or Python policy file is required.

The portable `.clang*` links use an ignored local cache. Prepare it explicitly:

```sh
ln -s "${XDG_CONFIG_HOME:-$HOME/.config}/clang" .quality-style
git config --show-origin --get core.hooksPath
```

If the cache already exists, inspect it before changing it. CI checks out the
central config default branch once, logs that exact revision and copies its Clang
files into the cache. The next PR run sees updated central styles.

PRs targeting `main` run one sequential required `quality` job: standard
Conventional Commit and PR-title actions, warning-free build/CTest and offline
Python tests, ASan/UBSan build/CTest, Lizard, cppcheck and final clang-format.
The ordinary CI build also enables `MSC_ENABLE_COVERAGE=ON` and generates gcovr
8.7 HTML/XML reports. It uses Debian's backported Mesa packages. The sanitizer
step uses a pinned surfaceless EGL/llvmpipe build of the same Mesa release with
the [Zen L3 affinity patch](.github/ci/mesa-26.1.6-l3-affinity.patch), which
releases the affinity table with the driver module. Coverage and sanitizer
instrumentation are mutually exclusive and must never be used for performance
measurements. Test XML, logs
and coverage are retained as a versioned artifact for 14 days.
Builds and analyzers check the proposed merge tree; commit policy checks PR
commits. CI has no source write permission. Remote main protection requires PRs
and the strict/up-to-date check, including admins; no bypass or history rewriting.

## Headless renderer regression checks

After configuring the ordinary quality build above, enable the developer-only
OpenGL tests explicitly:

```sh
.quality-venv/bin/cmake -S . -B build/quality -DMSC_ENABLE_OPENGL_TESTS=ON
.quality-venv/bin/cmake --build build/quality --target mystarceiling_opengl_tests --parallel 2
EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 .quality-venv/bin/ctest --test-dir build/quality -L opengl --output-on-failure --no-tests=error
```

The option defaults to OFF and adds no viewer controls. These tests use the
existing GLFW null platform and a system EGL/OpenGL 3.3 provider; Mesa's software
renderer permits a run without a display or graphics-device access. No new
download or bundled provider is introduced. An unavailable context is reported
as a GTest skip with its reason; skipped tests do not establish GPU validation.
Once a context is available, shader, allocation and assertion failures fail tests.
The target receives the same first-party warning and sanitizer policy as the
existing tests. In x86 sanitizer builds, CTest sets
`GALLIUM_OVERRIDE_CPU_CAPS=nosse` only for these headless tests. This documented
Mesa portable-path override avoids a driver-unload allocation report while
keeping ASan, UBSan and leak detection enabled. Ordinary tests and the viewer use
the default driver path. Direct invocation of the test executable does not apply
CTest's environment property; set the override explicitly for that case. See the
[workaround evidence and coverage limits](docs/decisions/stellar-appearance-trial.md#headless-leak-check-workaround--2026-10-31).
This is a test-only workaround, not a Mesa fix or a performance configuration.
The hosted Quality job selects Mesa from Debian trixie-backports and logs the
installed provider versions. Trixie's Mesa 25.0.7 still reports EGL/driver
allocations at GLFW teardown with the portable-path override. Both hosted
correctness builds run their OpenGL tests against the backported provider.

Checks exercise production shader code, compact instance upload, light
accumulation and display drawing. They compare CPU/shader light before tone
mapping, verify signed exposure weights, RGB8 linearity, additive overlap and
single sRGB encoding, and check deterministic animation plus Space freeze/resume.
The resize check covers floating attachment reallocation and viewport bounds
inside a fixed EGL pbuffer, not native-window resize events. These are correctness
checks, not benchmarks or physical calibration. Float comparisons allow shader
precision differences; display comparisons allow framebuffer quantization.

## Rendering benchmarks

Benchmarks are opt-in and use an optimized build with neither coverage nor
sanitizers. Keep the existing Debug Conan install for correctness checks; make
a separate Release dependency install and build:

```sh
conan install . -pr:h ./profiles/gcc16 -pr:b ./profiles/gcc16 -s:h build_type=Release -s:b build_type=Release -of build/conan-release --build=missing
cmake -S . -B build/benchmarks -DCMAKE_TOOLCHAIN_FILE="$PWD/build/conan-release/conan_toolchain.cmake" -DCMAKE_BUILD_TYPE=Release -DMSC_ENABLE_BENCHMARKS=ON -DMSC_ENABLE_TESTS=OFF -DMSC_WARNINGS_AS_ERRORS=ON -DPython_EXECUTABLE="$VIRTUAL_ENV/bin/python"
cmake --build build/benchmarks --target mystarceiling_bench --parallel 2
bin/release/msc_bench --benchmark_format=console,json --benchmark_out=/tmp/msc-benchmarks.json
```

All first-party executables use ignored `bin/release/`, `bin/debug/`,
`bin/sanitizers/` or `bin/coverage/` directories, created by CMake as needed.
Different build trees of the same type share that destination; do not build
them concurrently. `--benchmark_list_tests=true` lists cases without fixtures.
Use `--benchmark_filter='^cpu/'` for CPU cases or `'^gpu/'` for the renderer.
GPU cases require a system EGL/OpenGL 3.3 provider and timestamp queries. They
use no visible window, VSync or presentation timing. The benchmark records the
actual GL provider and never forces a software driver. Unsupported cases report
an error in the result and cause a nonzero exit; they are not zero-cost results.

`--benchmark_filter='^gpu/production_render/'` selects the original baseline;
`'^gpu/production_render_passes/'` selects the separate pass-instrumented cases.
Both use matched counts and replay. The pass table reports Total render, Star
rendering and Final image conversion in milliseconds/frame, without a
CPU-submission claim. Its extra timestamp probes can perturb timing; compare matched baseline and instrumented
results rather than treating instrumentation as an optimization. Pass sums need
not equal the outer batch duration. Query layout and raw counters are specified
in the [M3 measurement contract](docs/milestones/m3-benchmarking.md#slice-2--production-render-pass-attribution).

`--benchmark_experiments=rays:12,rays:24` adds the selected ray-count pass
and kernel cases. Filter the enabled cases by native name if needed. Compare them with the existing four-ray pass
cases. Only ray count changes; widths, light fractions, support, geometry and
replay stay fixed. These are production ray-profile sensitivity measurements,
not an additive cost per ray. The per-case `ray_count` and workload identity are
retained in JSON; see the [slice 3 contract](docs/milestones/m3-benchmarking.md#slice-3--ray-profile-scaling).

`--benchmark_experiments=twinkle-off` adds one benchmark-only unit-gain
variant per selected count. Compare with the four-ray
production **pass** cases using the same 50-marker probe, not the two-marker
baseline. This measures render sensitivity to bypassing vertex twinkle; changed
light and compiler behavior prevent an additive ALU-cost interpretation. See the
[canonical slice 4 contract](docs/milestones/m3-benchmarking.md#slice-4--twinkle-identity-experiment).

`uniform-shape` and `uniform-shape-twinkle-off` enable constant-density
full-quad experiments with production or unit-gain vertex light. Their deltas
describe whole-program sensitivity to the changed appearance. The default
singleton has 15 cases. An explicit C-count list registers 10*C+5 ordinary
cases, plus the chosen experiments. The linked replay retains one separate
memory worker record per repetition and count. See the
[slice 6 contract](docs/milestones/m3-benchmarking.md#slice-6--flat-profile-dependency-experiments)
and [slice 9 contract](docs/milestones/m3-benchmarking.md#slice-9--instance-packing-and-buffer-setup).

The count-dependent `gpu/kernel/magnitude_to_flux/`, `perceived_colour/` and
`vertex_light/` families appear as Magnitude to flux, Colour adjustment and
Combined star light. They evaluate all submitted records once per dispatch,
before rejection, with 16 fixed-clock dispatches per batch. These are
harness-inclusive GPU throughputs; production-frame cost cannot be reconstructed
by summing, subtracting or multiplying kernel rows. See the
[slice 10 contract](docs/milestones/m3-benchmarking.md#slice-10--magnitude-colour-and-combined-star-light).

One invocation runs the ordinary cases together. The optional CLI setting
`--benchmark_experiments=LIST` takes a comma-separated list and replaces the
optional `[benchmarks].experiments` TOML array. An absent setting or empty array
enables only the ordinary cases. An empty CLI value or `none` clears the
list for that run. Each requested experiment adds cases to the invocation.

| Option | What it adds |
| --- | --- |
| `rays:N` | Production pass for 3 to 24 streaks (four is already included). Counts 12 and 24 also add a qualified isolated profile case |
| `concentrated` | Star positions concentrated toward the centre |
| `magnitude-2.5` | Magnitude cutoff 2.5 |
| `resolution-1920x1080` | Larger render target |
| `twinkle-off` | Unit-gain vertex twinkle variant |
| `uniform-shape` | Constant-density star quads |
| `uniform-shape-twinkle-off` | Constant-density star quads plus unit-gain twinkle |

For example, `--benchmark_counts=250000,1000000 --benchmark_experiments=rays:12,twinkle-off`
adds both experiments while running the ordinary cases for both counts.
The normal render uses four streaks. The scene-condition experiments have
these native identities:

| Human label | Native family and arguments | Changed condition |
| --- | --- | --- |
| Concentrated positions | `gpu/render_workloads/render_passes/concentrated/{N}/1280/720` | Central-star angular concentration |
| Magnitude limit 2.5 | `gpu/render_workloads/render_passes/limitingmag2.5/{N}/1280/720` | Magnitude cutoff only |
| 1920x1080 | `gpu/render_workloads/render_passes/resolution/{N}/1920/1080` | Attachment dimensions only |

Each name ends in `/manual_time`. They retain production shaders, four rays,
16 replay clocks, 1/30 s exposure and 50 timestamp markers per batch. The three
GPU stage durations and raw totals use the existing per-frame normalization;
there is no CPU-submission metric. Seven repetitions yield 105 timing records
for one count with experiments off, plus seven separate memory records.
Filters select from the enabled cases. These three conditions have no fitted models or
predictions. See the [slice 8 contract](docs/milestones/m3-benchmarking.md#slice-8--bounded-rendering-conditions)
for transformations, diagnostic counts, identity and scientific limits.

The MSC output adapter accepts these pairs:

| `--benchmark_format` | `--benchmark_out` | Result |
| --- | --- | --- |
| `console` | `stdout` | Human-readable stdout |
| `json` | `stdout` | JSON only on stdout |
| `json` | literal filename | One JSON file |
| `console,json` | literal filename | Human-readable stdout and one JSON file |
| `none` | anything | Warning on stderr, successful return, no measurements |
| anything | `none` | Warning on stderr, successful return, no measurements |
| `console,json` | `stdout` | Error: incompatible stream contents |
| `console` | literal filename | Error: no JSON format selected |

A format list is a set; `none` cannot be combined with another format. Filenames
are literal: no `.json` suffix is appended. `./none` names a file rather than
the disable sentinel. Relative CLI paths use the working directory. Relative
TOML paths use the config directory. Diagnostics go to stderr.

`--config FILE` chooses the viewer configuration location. Consumed defaults
must exist with the correct TOML types; no benchmark invocation creates or edits
configuration. Fully explicit ordinary controls bypass even a malformed unused
file. Any read of malformed TOML fails. Each setting resolves **CLI > its
corresponding Google Benchmark environment variable > TOML**; unused overridden
values are not type checked. Explicit malformed CLI occurrences remain errors,
even before a later valid duplicate. Optional `predict` and `compare` are off when
absent; they are read when another consumed default opens configuration.

The generated defaults are shown in the [configuration example](docs/decisions/application-controls.md#configuration-example). Output and
workload keys live in `[benchmarks]`: `formats` (string array), `json_output`
(string), `reference_count` (positive integer), `counts` (positive integer array,
empty for auto), `memory_budget_mib` (positive integer), `allow_extrapolation`
(boolean), optional `predict` (positive integer), optional `compare` (path string),
optional `experiments` (string array, empty by default),
and `compare_threshold_percent` (finite number, generated default 2.0; required
only when comparison consumes it). Optional `console_width` is an integer; 0 means
automatic terminal width with an 80-column fallback. Relative TOML paths use the config directory.

`[benchmarks.framework]` supplies these ordinary controls:

| TOML key/type | CLI flag | Corresponding environment |
| --- | --- | --- |
| `min_time` string, `"0.5s"` | `--benchmark_min_time` | `BENCHMARK_MIN_TIME` |
| `min_warmup_time` number, `0.0` | `--benchmark_min_warmup_time` | `BENCHMARK_MIN_WARMUP_TIME` |
| `repetitions` integer, `7` | `--benchmark_repetitions` | `BENCHMARK_REPETITIONS` |
| `filter` string, `""` | `--benchmark_filter` | `BENCHMARK_FILTER` |
| `enable_random_interleaving` boolean, `false` | `--benchmark_enable_random_interleaving` | `BENCHMARK_ENABLE_RANDOM_INTERLEAVING` |
| `dry_run` boolean, `false` | `--benchmark_dry_run` | `BENCHMARK_DRY_RUN` |
| `time_unit` string, `""` (native) | `--benchmark_time_unit` | `BENCHMARK_TIME_UNIT` |
| `perf_counters` string array, `[]` | `--benchmark_perf_counters` | `BENCHMARK_PERF_COUNTERS` |
| `context` table of strings, `{}` | `--benchmark_context=key=value,...` | `BENCHMARK_CONTEXT` |
| `verbosity` nonnegative integer, `0` | `--v` | `V` |

Output `formats` and `json_output` also accept `BENCHMARK_FORMAT` and
`BENCHMARK_OUT` below CLI priority. Context maps and counter lists replace the
lower-priority value. MSC/GPU and native hardware identity context keys are
reserved. Effective values, original inputs, normalization and sources are
reported in JSON; these global controls are not claims about observed iterations.
Dry-run/case overrides and framework calibration can change actual execution.
Every native repetition remains retained, including when aggregate-only display
is requested. `--benchmark_counters_tabular` is rejected because it has no effect
on MSC tables. The always-colour human-output contract remains in force.

Count selection uses positive decimal integers:

```sh
# Auto selects only the reference; budget is planned explicit buffers, not RSS.
bin/release/msc_bench --benchmark_format=console --benchmark_out=stdout \
  --benchmark_counts=auto --benchmark_reference=1000000 --benchmark_memory_budget_mib=2048
# Small explicit sweep; other controls come from configured defaults.
bin/release/msc_bench --benchmark_format=console,json --benchmark_out=/tmp/sweep.json \
  --benchmark_counts=64,128,256,512 --benchmark_memory_budget_mib=32 \
  --benchmark_filter='^cpu/' --benchmark_min_time=1x --benchmark_repetitions=2
bin/release/msc_bench legend
```

Auto selects only `reference_count` (default 1000000). TOML `counts=[]` has the
same meaning, including for existing files. An explicit list requests every size;
any over-budget count fails, and an explicit reference must belong to the list.
Defaults include 2048 MiB. The budget covers planned CPU/GPU buffers for one case,
with checked API/arithmetic limits, excluding opaque driver/context allocations;
it is not measured RSS or VRAM. List mode uses informational defaults without
configuration I/O. `msc_bench legend` is standalone and uses no configuration,
framework initialization, GL, fixtures or output files.

Human output shows every measured selected size and both scintillation exposures.
Count-dependent cases appear under exact, space-grouped `Count:` headings in
ascending order. Coordinate conversion runs once on a fixed batch independently
of scene counts. It defaults to 1 000 000 conversions, capped by the memory
budget, and appears with the other fixed workloads. Within each scope,
headings distinguish CPU preparation, Normal rendering (separate Overall timing
and Stage timings tables), Rendering experiments (stage timings), and GPU
calculation throughput (isolated kernels). Experiments include 12/24 light
streaks, Twinkle off, Uniform star shape, Uniform + twinkle off, Concentrated
positions, Magnitude limit 2.5 and 1920x1080. Normal render
is the four-streak reference. Unknown families retain native labels under Other
workloads rather than being classified by a namespace prefix.

`cpu/startup/pack_instances/{N}/manual_time` packs a fresh allocating vector;
CPU instance packing shows scoped CPU/wall ns/star, stars/s and duration CVs.
`renderer/startup/instance_buffer_setup/{N}/manual_time` shows helper-return and
completed host-wall ms/setup and their CVs in its own section. The completed
interval includes the return interval and the following `glFinish`; do not add
them. Prepacking/context, queue drain, validation and destruction are untimed.
This repeated setup reuses context/driver caches and includes allocation/staging/
waiting; it is not cold startup, physical residency or exclusive transfer bandwidth.
Full packing, buffer, attribute and content validation runs once in untimed
preparation/rehearsal per benchmark callback invocation, not in every measured
adaptive iteration. Measured packing retains clock endpoints and observability
barriers, with vector destruction after both endpoints. Measured setup retains
fresh objects, queue drain, post-endpoint GL error checks, destruction and cleanup
completion each iteration, without full content/attribute readback. Both families
retain one rehearsal, protocol v1, raw totals, clocks, layout offsets/stride/
alignment, payload bytes and operation counts in JSON.
Packing uses `CLOCK_THREAD_CPUTIME_ID` and `CLOCK_MONOTONIC` scoped totals,
not native framework CPU time. A zero scoped CPU interval is displayed, with its
reciprocal unavailable; wall/completed intervals must be positive. Native loop/
cleanup CPU observations remain JSON-only for GL setup. Neither family fits a
scaling model. Planned serial peak bytes include inputs, packed records, GL
payload and bounded validation scratch; they are not measured RSS or VRAM.

CPU `ns/op` is retained. Durations and
fractional `ops/s` use three decimals with space-grouped thousands (for example
`12 822 490.525`); very small nonzero values use scientific notation. This is
presentation rounding; raw JSON numbers retain precision. GPU units appear only
in column headers, with bare numeric cells. Exposure labels mean 1/30 or 1/60 s,
not FPS: Prepare twinkle 1/30 s and Prepare twinkle 1/60 s are CPU shared-wave
preparation. Calculation labels are Project + reject, Per-star twinkle,
Core + halo 1280x720 and 4/12/24 streak sum 1280x720. Native case names, filters
and all legacy 19 case identities and metrics remain unchanged.

Rays mean one-sided elongated light spokes in the image: four spokes form a
cross with four arms. This is an artistic star profile, not light paths or a calibrated diffraction
model. Four rays remain the default; internal settings support 3..24. The
default 4% ray light fraction is split among normalized ray weights; 12/24 changes
profile count rather than multiplying ray flux by 3/6. Fraction settings stay
unchanged.

Durations and reciprocal rates are calculated per repetition before taking
separate unweighted medians. CPU time CVs use durations, as do GPU CVs:
`100 * sample standard deviation / arithmetic mean`. CV is unavailable with one
sample or zero mean. It is neither frame jitter nor a confidence interval.
The baseline reports GPU total-render ms/frame and host-submission us/frame;
instrumented rows report three GPU stage ms/frame values. Star rendering writes
an offscreen HDR buffer; final image conversion applies tone mapping and sRGB
encoding. No Qt UI or swap/presentation timing is measured. GPU/host intervals
overlap, and pass sums need not equal total render. See `msc_bench legend`
for the stage boundaries, shared 24-wave model and statistics reference.

Failures retain details and a nonzero exit; any failed repetition suppresses all
metrics for that case. Missing, negative or nonfinite metrics, and invalid CPU
rate durations, display `--`. Measured zero GPU pass durations remain valid.
JSON keeps every repetition/error, aggregate, normalized counter and raw total.
Nonfinite native numeric tokens become JSON null, retaining the field without
inventing a zero measurement.
Normal success output contains identity, tables and progress without explanatory
footers. CPU-only runs do not initialize a GPU.

`--benchmark_predict=N` adds an explicitly estimated table, separate from the
reference measurements. Out-of-range estimates require
`--benchmark_allow_extrapolation=true` and are labelled extrapolated. Unavailable
models/predictions include reasons. JSON always includes `msc_scaling` model
analysis; the [canonical scaling contract](docs/milestones/m3-benchmarking.md#slice-5--count-sweeps-and-scaling-analysis)
defines validation and units. No offline estimator is required.

Human console results are always coloured, including redirected human output.
There is no colour switch; `BENCHMARK_COLOR` does not control presentation. JSON,
help/list/legend output and disabled invocations receive no presentation escapes.
Full metadata, labels, raw totals and individual repetitions remain in JSON.

Generated configuration defaults to **seven repetitions**.
`--benchmark_repetitions=N` overrides `BENCHMARK_REPETITIONS`, then TOML.
Consumed repetition values must be positive 32-bit integers; zero is rejected. A repetition records an average across its timed batches;
the console medians describe durations/rates and CVs describe durations,
not individual-frame latency. With an explicit single repetition, variability is
unavailable.

`--benchmark_compare=OLD.json` loads and validates an immutable snapshot before
output preparation, fixtures or GL work. Help/version/legend/list and disabled
output do not open it. No baseline is selected or updated automatically. An output
path aliasing the baseline is rejected before preparation and before publication,
including symbolic and hard links. JSON records the original byte count and an
explicit **CRC32 (non-security)** checksum of those bytes.

Comparisons match exact raw native case names/arguments/threads and metric units,
fixture version/seed, batch normalization, and relevant GPU settings, replay,
shader/probe versions. Compiler flags, optimization/instrumentation, framework,
hardware/backend/provider and scheduling/progress metadata must match. Source/git
hashes may differ. Output format/path, reference, filter and global count-list
differences permit overlapping cases. Missing required metadata produces an
unavailable reason. Failed, partial or duplicate cases suppress their comparisons;
other cases remain usable. The three slice 8 families additionally require
complete per-case condition/transformation versions, effective numerical settings,
joint eligibility and centre-tile diagnostics; legacy cases retain their existing
requirements. New condition metadata does not change legacy global settings or
kernel identities. New-only/old-only rows describe selection differences.
Startup comparisons additionally require per-case layout, clock, timing protocol,
payload and operation identities. Renderer setup requires backend, GL provider/
version and GLFW identities even with its `renderer/` prefix, without GPU timestamp,
replay or shader requirements. CPU packing does not require GL provider identity.
A legacy 19-case report retains 19 overlapping cases and 53 comparable metrics;
the two additions initially show new only (six metrics). These identity additions
do not change legacy requirements. M3 attribution remains incomplete: whole-pass,
kernel and sensitivity observations are not exclusive costs of each helper.
Zero GPU measurements remain valid observations; undefined/resolution-limited
ratios receive no delta colour. Missing metrics receive reasons.

Each comparable metric cell reads `value (+X.X%)`, where the raw delta is
`100 * (new_median / old_median - 1)`. CPU throughput takes each repetition's
reciprocal **before** its own median. Lower duration is green; higher throughput
is green. The inclusive default `|delta| <= 2%` band is white. Beyond that band,
changes through 5% use a light shade, through 15% a medium shade, and larger
changes a strong shade. `--benchmark_compare_threshold_percent=N` overrides the
configured neutral band (finite percent in [0,100]). These are **observed practical
bands**, not statistical significance or a CI threshold gate. CV keeps its
descriptive meaning and receives no performance delta colour. One repetition
cannot estimate variability; multiple within-process repetitions still do not
establish confidence or equal temperature, power policy and competing load.

The versioned `msc_comparison` extension retains baseline identity, policy,
compatibility reasons, raw repetition values, medians, observed ranges and raw
deltas alongside unchanged native repetition/counter data. `msc_effective_settings`
records effective values and sources. ANSI escapes are excluded from column-width
calculations so inline changes remain aligned.

Interactive stderr keeps elapsed time and case progress on one line, refreshing
every 250 ms and when the case changes. Elapsed time stays in decimal seconds
(for example `130.0s`); there is no progress bar or ETA. For example, `[3/12; 2 done]` identifies
the third distinct case first started among twelve selected cases, with two cases
fully processed. Calibration and repetitions reuse the same ordinal. With random
interleaving an earlier case may reappear; the completed count remains monotonic.
Completion includes failed cases and does not mean they passed.

The total comes from the initialized framework's own selection through a public
no-execution reporter gate. That preflight runs no Setup callbacks, fixtures or
GL work. Elapsed measurement time includes setup/warmup/calibration and excludes
selection. Empty/invalid selections fail without a successful `0/0` completion;
help/list/disabled paths retain their existing no-work behavior. Noninteractive
diagnostics omit periodic cursor updates. Reporting stops before final output;
JSON stdout stays machine-readable. Progress identity/refresh information is
recorded with the run because live reporting can add system activity. No ETA,
completion percentage or unobserved repetition position is inferred.
Custom `--benchmark_context` keys beginning `msc_`, `gpu_`, `gl_`, `glsl_` or
`glfw_` are reserved for measured build, invocation and provider identity.

The separate optional `benchmark observations` workflow measures one fixed
one-million coordinate batch and the two shared scintillation exposures, at
seven repetitions each. Older four-case observations remain readable. Its filter selects only
`^cpu/(icrs_to_enu|scintillation_frame)/` on PRs/main and through **Run workflow**.
Scoped packing remains in full-suite JSON and normal comparisons; it does not
enter this existing history cohort or expand its schema. Extending hosted history
to packing requires a separate schema/cohort task. JSON is retained for 30 days
under an artifact name containing commit, run and attempt IDs. It is an observation job,
not a required merge check or a pre-push hook; no performance threshold runs on
shared hosted hardware. GPU performance must be measured on a suitable machine.
Use matched build/workload/backend metadata and repeated observations before
comparing versions; a difference between two noisy CI runs is not proof of an
optimization.


### Compact output and optional comparison baselines

`--benchmark_console_width=N` overrides optional `[benchmarks] console_width`.
Zero selects automatic terminal columns, then valid `COLUMNS`, then 80 columns.
Human output uses ascending count groups and separate fixed workloads; wide
metric tables split into compact blocks without dropping precision or statistics.
The native JSON preserves full case identifiers and samples. Width is cosmetic.

A nonexistent `--benchmark_compare`/TOML `compare` path skips comparison and runs
normally, recording skipped provenance. Existing invalid/unreadable baselines
still fail, and a report cannot overwrite an existing comparison input. To keep
a stable reference, use distinct baseline and new-result paths.

Six GPU kernel cases add projection/rejection, per-star twinkle, core/halo and
4/12/24-ray profile throughput. They reuse production calculations with observable
outputs and checks outside timing. Kernel ns/evaluation and evaluations/s include
GPU input/output and harness costs; they are not production function instruction
latencies. See the [slice 7 boundary](docs/milestones/m3-benchmarking.md#slice-7--responsive-output-and-gpu-kernels).

The linked stars-only workload uses `owned/star_replay/{N}/iterations:1/manual_time`
(one fixed native iteration; the canonical raw ID omits `iterations:1`). It
prepares one exact-N catalogue per count, then pairs a fresh timing worker with
a fresh memory worker per global repetition (default seven). Selection, first
completed frame, independent selection-to-first-frame, and 16-frame warmed mean
remain separate metrics; child selection CPU is separate from parent harness
CPU. `msc_owned_workloads` retains all paired records and frame/memory/footprint
evidence. The default registry has 15 cases and 105 timing records plus seven
memory records. Three explicit counts run 35 ordinary cases. Use
`--benchmark_counts=250000,1000000,4000000` for the specified sweep. See the
[linked workload contract](docs/milestones/m3-benchmarking.md#linked-stars-only-selection-and-rendering-contract)
for exact boundaries, RSS limitations, data ledgers and comparison gates.
The console shows linked timing and observed process RAM with repetition
statistics. Declared footprint totals and ratios appear once per count. Raw
footprints for every repetition remain in JSON.
Run `msc_bench legend` for the measurement boundaries and comparison colours.

For the owned fixed protocol keep `--benchmark_min_warmup_time=0` (default).
Positive native warmup rejects the owned case before any preparation; legacy
families retain their existing warmup controls.
