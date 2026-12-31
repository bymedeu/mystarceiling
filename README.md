<div align="center">

<img width="100%" src="docs/assets/night-sky-banner.svg" alt="MyStarCeiling night sky"/>

# MyStarCeiling

Offline stellar catalogues and animated sky rendering.

![C++26](https://img.shields.io/badge/C%2B%2B-26-00599C?logo=cplusplus)
![Linux](https://img.shields.io/badge/Platform-Linux-0F172A?logo=linux)

</div>

MyStarCeiling is a C++26 application for preparing astronomical catalogues and
rendering animated stellar skies with OpenGL. It works with local data and
includes a separate Google Benchmark executable.

## Capabilities

- Build compact, brightness-ordered binary catalogues from Gaia and Hipparcos-2 data.
- Inspect catalogue metadata and load a requested prefix without reopening raw sources.
- Render magnitude-driven light, prepared stellar colours, glow, rays and deterministic scintillation.
- Measure CPU operations, GPU kernels and rendering stages; retain samples in JSON,
  and compare compatible benchmark runs.

Choose an observer and an initial sky instant at launch. The camera starts
at the zenith while astronomical time runs and the stars twinkle. **W** and
**S** aim toward the north and south celestial poles and stop when they reach
them. **A** and **D** turn around the celestial axis and rotate the view around
the centered pole when the camera is aimed there. **Q** and **E** zoom out
and in. You can look below the geometric horizon, including while astronomical
time is paused.

**K** toggles astronomical pause, **J** and **L** progressively slow or speed up
playback, and **I** reverses direction. Tap for a small step or hold to ramp
the rate. **Space** toggles picture mode, which holds the current view and
freezes both clocks. **Escape** closes the window. During playback, OpenGL
rotates the loaded stellar directions to the current sky instant before
projecting them through the camera.

## Quick start

Follow the [build instructions](CONTRIBUTING.md) to configure the pinned toolchain
and native dependencies, then compile:

```sh
cmake --build build/quality --parallel 2
```

Open an existing prepared catalogue:

```sh
bin/debug/msc catalogue info --catalogue /path/to/catalogue.bin
bin/debug/msc view --catalogue /path/to/catalogue.bin --magnitude 6 --quantity 128000 \
  --location '43.6045, 1.4440' --time '2026-01-15 21:30' --timezone Europe/Paris
```

`view` requires `--location` or a saved `[view].location` string. `--location`
takes precedence, and an invalid value stops the launch. Coordinates work
without extra data. For names such as `Toulouse, France`, follow the
[offline place-name setup](docs/decisions/application-controls.md#offline-place-name-setup).

`--time` overrides the optional quoted `[view].time` setting. With neither,
the viewer samples the current instant once at launch. Pass `--time now` to
override a saved timestamp. The viewer prints the local start time, zone and
UTC replay timestamp to stdout. In a terminal, stdout also shows the live UTC
sky time, playback speed, camera angles and key feedback. Use `--time 2016-01-01T00:00:00Z` to
reproduce the former fixed instant. See the [startup time reference](docs/decisions/application-controls.md#startup-time)
for accepted timestamps and zone selection. The viewer shows an approximate
sky by rotating prepared J2016 stellar directions.

Use `--time-paused=true` to start paused and `--time-speed=N`
to set the initial speed. The default `100` is real time, `1` is 0.01×, and
`1000` is 10×. The viewer displays rates as multipliers such as `x1` and
`x3.76`. See the [playback controls](docs/decisions/application-controls.md#astronomical-playback)
for TOML settings and configurable keys. The [camera reference](docs/decisions/application-controls.md#camera-and-zoom)
describes projection, field of view and the display magnitude cutoff.

To prepare a catalogue from local source files:

```sh
bin/debug/msc catalogue build \
  --gaia /path/to/gaia.csv.gz \
  --hipparcos /path/to/hipparcos-supplement.csv.gz \
  --catalogue /path/to/catalogue.bin --capacity 128000
```

Fresh configurations build and load 128 000 records by default. The optional
`--magnitude` sets an inclusive G-like cutoff before scene construction. With a cutoff,
`--quantity` caps the number loaded. The viewer reports which limit was reached
and how many loaded stars were above the horizon at launch. See the
[catalogue documentation](docs/README.md) for source preparation and data conventions.

Settings use the XDG configuration directory, normally
`~/.config/mystarceiling/config.toml`. Use `--config FILE` to choose another file;
CLI overrides apply to the current invocation. Run `bin/debug/msc --help` for
available commands and options.

CMake creates executables under `bin/debug/` and `bin/release/`, with separate
sanitizer and coverage directories.

## Benchmarks

Build the [optimized benchmark target](CONTRIBUTING.md#rendering-benchmarks), then
record a baseline and compare a later run:

```sh
bin/release/msc_bench --benchmark_format=console,json --benchmark_out=/tmp/baseline.json
bin/release/msc_bench --benchmark_format=console,json \
  --benchmark_compare=/tmp/baseline.json --benchmark_out=/tmp/current.json
bin/release/msc_bench legend
```

Rendering defaults to one million submitted stars and seven repetitions per
case. The default suite registers all 21 cases, including CPU instance packing,
completed instance-buffer setup, concentrated positions, a magnitude limit of
2.5 and 1920×1080 rendering alongside the existing normal reference. Counts,
filters, timing and output settings are configurable in TOML or through the CLI. Console tables group each selected size into CPU preparation,
Normal rendering (overall and stage timings), Rendering experiments, and isolated
GPU calculation throughput, with fixed workloads shown once. Packing uses scoped
CPU/wall ns per star and stars/s; buffer setup has a separate host-wall ms/setup
section. Its return and completed intervals overlap. These preparation cases
have no scaling models. See the
[measurement contract](docs/milestones/m3-benchmarking.md#slice-9--instance-packing-and-buffer-setup)
for timing boundaries and interpretation.
Clear labels such as Twinkle off and Uniform star shape describe appearance changes; inline
comparison deltas remain available. JSON retains native case IDs, individual
repetitions and measurement metadata. Progress shows elapsed decimal seconds
without a bar or ETA; `msc_bench legend` explains labels, exposure units and light
streaks.

## Documentation

- [Documentation index and catalogue preparation](docs/README.md)
- [CLI and configuration reference](docs/decisions/application-controls.md)
- [Rendering model and limits](docs/decisions/stellar-appearance-trial.md)
- [Benchmark methodology](docs/milestones/m3-benchmarking.md)
- [Build, testing and quality checks](CONTRIBUTING.md)
