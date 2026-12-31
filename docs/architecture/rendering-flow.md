# Rendering flow

This guide follows the data that MSC loads, prepares, submits and draws. The
[application controls](../decisions/application-controls.md) describe how to run
the viewer and the [benchmark contract](../milestones/m3-benchmarking.md) defines
what the offscreen workloads measure.

## Current pipeline

```mermaid
flowchart TB
    subgraph Offline["Offline catalogue construction"]
        Sources["Local Gaia and Hipparcos inputs"]
        Normalize["Normalize magnitude and colour<br/>prepare J2016 directions"]
        Merge["Resolve overlap and capacity<br/>sort by magnitude, provenance and ID"]
        Binary["Write and verify prepared binary"]
        Sources --> Normalize --> Merge --> Binary
    end

    subgraph Startup["Viewer startup"]
        Settings["Resolve settings, observer and startup UTC"]
        Read["Read admitted brightness prefix"]
        Prepare["Prepare reference ENU for every loaded star<br/>count above-horizon stars for reporting"]
        Upload["Pack 28-byte instances and index magnitude blocks<br/>upload full instance buffer once"]
        Settings --> Read --> Prepare --> Upload
    end
    Binary --> Read

    subgraph ViewerFrame["Interactive frame dispatch on the CPU"]
        Poll["Poll controls and advance separate clocks"]
        Sky["Astronomical UTC drives shared sky rotation"]
        Camera["Camera pose and zoom drive projection<br/>and the display magnitude cutoff"]
        Twinkle["Animation clock drives shared twinkle bands"]
        Submit["Submit a conservative magnitude-block prefix<br/>or the full buffer if the lookup is unsafe"]
        Poll --> Sky --> Submit
        Poll --> Camera --> Submit
        Poll --> Twinkle --> Submit
    end
    Upload --> Submit

    subgraph Benchmark["Offscreen baseline and owned replay on the CPU"]
        SelectBench["Workload defines fixture, selection, pose and replay"]
        FixedScene["Fixed path prepares and uploads a scene<br/>owned replay selects above-horizon stars once"]
        BenchSubmit["Submit fixed-scene instances with replay uniforms"]
        SelectBench --> FixedScene --> BenchSubmit
    end

    subgraph GPU["OpenGL rendering"]
        Vertex["Viewer vertex path rotates reference ENU into camera space<br/>checks camera forward and exact display cutoff"]
        FixedVertex["Fixed-zenith vertex path uses supplied ENU<br/>and checks local Up and magnitude"]
        Quad["Vertex shader projects expanded quads<br/>and computes flux, colour and twinkle"]
        Fragments["Rasterize and shade core, halo and rays"]
        Linear["Add footprints in linear RGBA32F"]
        Display["Fullscreen tone map and encode sRGB"]
        Vertex --> Quad
        FixedVertex --> Quad
        Quad --> Fragments --> Linear --> Display
    end
    Submit --> Vertex
    BenchSubmit --> FixedVertex
    Display -->|Viewer| Present["Swap window buffers, report state and pace frames"]
    Display -->|Offscreen benchmark| Observe["Observe completion or GPU timestamps per workload"]
    Present -->|Next frame| Poll
```

| Stage | What controls the work |
| --- | --- |
| Catalogue construction | `msc catalogue build` prepares observer-independent records, including application of proper motion to J2016. It resolves the Hipparcos/Gaia overlap, applies capacity, sorts by brightness with stable provenance and ID tie-breaking, then verifies and publishes the prepared binary. [Build command](../../src/cli/catalogue_commands.cc) · [Preparation](../../src/catalogue/prepare_star.hh) · [Selection and sort](../../src/catalogue/select_brightest.cc) |
| Load and upload | `prepare_view` resolves observer and startup time and reads a prefix bounded by quantity, optional inclusive `--magnitude` and file end. It converts all admitted directions to reference east, north and Up (ENU) and derives stable animation keys. The startup above-horizon count is diagnostic. GPU-resident playback uploads the packed instances once and derives an index of the first packed magnitude in each 256-star block when the packed magnitudes are finite and nondecreasing. [Launch](../../src/cli/launch.cc) · [Binary reader](../../src/catalogue/binary_catalogue.cc) · [Scene preparation](../../src/cli/scene_stars.cc) · [Resource initialization](../../src/render/appearance_trial_resources.cc) |
| Clocks and camera | Playback samples UTC from a monotonic clock and derives a shared rotation about the local celestial pole relative to the startup Earth angle. The preview uses UTC as approximate UT1 and rigid J2016 directions. Camera motion and animation have separate state. With default controls, K pauses astronomy and Space enters picture mode, holding the pose and both clocks. [Viewer loop](../../src/render/appearance_trial.cc) · [Playback](../../src/render/appearance_trial_playback.cc) · [Camera](../../src/render/appearance_trial_camera.cc) · [Controls](../../src/render/appearance_trial_controls.cc) |
| Draw-time selection | Zoom moves the cutoff from at most G6 toward the faintest loaded star. The CPU submits any magnitude block that could contain eligible instances. The shader checks each submitted magnitude against the same float cutoff and rejects directions at or behind its camera-forward threshold. With an unsafe or unavailable block lookup the full uploaded count goes through the same shader. Negative local Up is drawable from a suitable camera pose. Expanded quads allow footprints to overlap the viewport edge. [Draw and prefix selection](../../src/render/appearance_trial_draw.cc) · [Vertex shaders](../../src/render/appearance_trial_shaders.hh) · [Playback regression tests](../../tests/render/opengl_playback_tests.cc) |
| Light and presentation | The vertex stage derives light from magnitude and colour, including the interactive faint-star flux compression and keyed twinkle at the zenith calibration across elevations. Fragments evaluate the core, halo and rays. Additive blending sums the footprints in the linear floating-point attachment. The fullscreen pass applies `rgb / (1 + max(rgb))` tone mapping and one sRGB encoding before the viewer swaps. [Shader stages](../../src/render/appearance_trial_shaders.hh) · [Draw passes](../../src/render/appearance_trial_draw.cc) |
| Benchmark dispatch | The baseline renders a fixed scene and uses a separate offscreen context with no window presentation. The linked owned workload uses fresh workers and selects above-horizon stars in double precision before pack/upload, then replays fixed animation samples. Its fixed-zenith shader checks Up. CPU kernel and packing benchmarks follow their own scopes. Keep these timing and selection boundaries separate from native viewer playback. [GPU cases](../../src/bench/gpu_cases.cc) · [Owned replay](../../src/bench/owned_replay.cc) · [Offscreen context](../../src/bench/gpu.cc) |

## Future selection and lighting

The following diagram maps candidate insertion points. See the [M6 performance
card](https://github.com/users/bymedeu/projects/5?pane=issue&itemId=336955663)
for the measurement scope and the [product contract](../product-contract.md)
for scene and projection boundaries.

```mermaid
flowchart TB
    ReadPlan["Before record reads<br/>indexed request with explicit coverage"]
    Admitted["Admitted sources and their coverage"]
    PreparePlan["Before prepare and upload<br/>choose representation and coverage"]
    Full["Full GPU-resident playback"]
    Reduced["Covered reduced GPU buffer<br/>horizon, time interval or padded region"]
    Snapshots["CPU-streamed snapshots<br/>reuse or rebuild current ENU"]
    Request["Frame request<br/>observer, time, policy, camera and appearance"]
    Coverage{"Is a compatible buffer ready<br/>for this frame?"}
    Restore["Select ready full buffer or restore admitted input<br/>and finish preparation and upload"]
    Draw["Dispatch a covered draw<br/>current ENU snapshots skip sky rotation"]
    Light["Future light inputs<br/>admitted source photometry, observer and time,<br/>sky conditions and other light sources"]
    Detect["Individual detectability"]
    Background["Diffuse or background light"]
    Accumulate["Linear accumulation"]
    Present["Display response"]

    ReadPlan --> Admitted --> PreparePlan
    PreparePlan --> Full --> Coverage
    PreparePlan --> Reduced --> Coverage
    PreparePlan --> Snapshots --> Coverage
    Request --> Coverage
    Coverage -->|Ready| Draw
    Coverage -->|Coverage missing| Restore --> Draw
    Admitted --> Light
    Request --> Light
    Light --> Detect --> Draw
    Light --> Background --> Accumulate
    Draw --> Accumulate --> Present
```

- **Before load and record reads.** The current brightness-prefix reader can
  bound I/O by quantity and magnitude. A future index or partitioned layout
  could also avoid decoding irrelevant ranges if the consumer requests and can
  prove that coverage. Preserve the semantics of the admitted brightness prefix.
  Account for the index, refill and any separate lighting input.
- **Before scene preparation and upload.** After admission, selection can reduce
  coordinate preparation, packing and the GPU payload. Horizon filtering belongs
  only to a consumer that guarantees a geometric horizon mask. For fixed
  directions and a fixed observer, a star's maximum altitude over a full
  rotation is `90° − |latitude − declination|`. A never-rises filter needs a
  conservative upper bound with an error margin. An interval set needs coverage
  across every instant in its declared interval, including reverse playback.
  The interactive viewer can look below the horizon, and its frustum can cross
  it even when the centre ray points upward. A regional cache needs a margin
  for expanded footprints, camera and sky motion, and refill latency.
- **At frame dispatch.** The existing magnitude prefix saves submitted instances
  while retaining the full uploaded payload. A candidate CPU-streamed snapshot
  would rotate, select, pack and upload at its update boundary. Feed current
  ENU into the camera and appearance stages without applying sky rotation a
  second time. Reuse a snapshot while the inputs that determine its coverage
  remain valid. Footprint-aware rejection can also be evaluated before expensive
  vertex appearance work, with parity checks at viewport edges.
- **Coverage and fallback.** Test the requested observer, instant, policy and pose
  against the representation's coverage before dispatch. When coverage is missing,
  use a compatible full buffer that is ready, or restore the same admitted prefix
  from retained sources or disk and prepare and upload a covered replacement.
  Keep showing the last valid frame or defer the change until the replacement
  is ready. Switch at a frame boundary with matching reference rotation and pose.
  Measure the peak cost of overlapping allocations as well as rebuild latency.
- **Light inputs.** Preserve access to the full admitted source data and evaluate
  light with observer, time and sky conditions. A source excluded from the
  individual-star draw can still matter to diffuse light. A future individual
  detectability decision belongs before star shading, while background light
  joins the linear accumulation before display conversion. A reduced input
  requires its own contribution bound. A deeper input requires broader
  catalogue admission. See the [illumination and detectability card](https://github.com/users/bymedeu/projects/5?pane=issue&itemId=336955802).

Compare candidates on matched admitted IDs, observer/time, camera, horizon
policy, framebuffer and appearance. Check eligibility and image parity within
declared tolerances, including edge footprints. Measure startup read, prepare,
pack and upload, recurrent CPU and GPU work, native frame cadence, steady and
peak memory, and refill stalls. A fixed-zenith offscreen replay and a freely
steerable native viewer have different measurement boundaries.

## Keeping this guide current

When changing a stage's inputs, selection policy, buffer lifetime or dispatch,
update the current diagram and its matching source row in the same PR. Check
the normal CLI path, the relevant benchmark path and the regression tests.
Keep candidates in the future section until the source and tests exercise them.
Link focused contracts or benchmark evidence for measured claims and use
repository-relative paths for source links so this guide works in a standalone
checkout.
