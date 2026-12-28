# Application controls and interface direction

The configured viewer, bounded catalogue reader, logging and catalogue build/info
commands are implemented. The [ceiling/output note](ceiling-product-output.md)
records product priorities and open decisions.

## Shared behavior

Future GUI settings must use the same validated application path as the CLI,
including catalogue selection, astronomy, visibility, projection and appearance
calculations. Invalid explicitly supplied values stop the launch. Future
interactive settings should apply without an app restart. Camera and appearance
controls may update immediately, while location, time or catalogue changes may
use an Apply action and keep the current visualization visible until it updates.

## Location and time

`msc view` uses one observer per process. Supply `--location VALUE` or save a
string as `location` in `[view]`. The CLI value takes precedence. The viewer
validates only the effective location value after checking the TOML schema.
A missing or invalid effective value stops the launch. An invalid `--location`
fails even if the saved value is valid, and a valid `--location` can override an
unresolvable saved string. Catalogue build and info do not resolve or require
an observer.

### Coordinates

Enter latitude first and longitude second. Pass the entire value as one argument.
Coordinate input bypasses the place file.

| Format | Example |
| --- | --- |
| Signed decimal degrees, comma-separated | `43.6045, 1.4440` |
| Decimal degrees with hemisphere letters | `43.6045° N, 1.4440° E` |
| Unicode degrees, minutes and seconds with hemisphere letters | `43°36′16″N 1°26′38″E` |
| ISO 6709-style decimal degrees | `+43.6045+001.4440/` |

The ISO 6709-style form requires a sign on both values, two latitude digits and
three longitude digits before the decimal points, and a trailing `/`. It accepts
latitude and longitude only. Latitude ranges from −90 to +90 degrees and
longitude from −180 to +180 degrees, inclusive. The viewer normalizes +180 to
−180 degrees. Latitude is positive north and longitude is positive east.

At startup, the resolved observer defines the local east, north and up axes.
`make_view_scene` supplies the observer and the Earth rotation angle to the
scene preparation step. That step transforms catalogue directions to the local
frame, then keeps stars with a positive up component. Changing location can
therefore change both where a star appears and whether it is above the horizon.

### Place names

Use `Toulouse, France` or qualify the city with its first-level administrative
region as in `Toulouse, Occitanie, France`. Names must match the canonical names
or their GeoNames ASCII forms exactly after folding ASCII letter case. The
country field also accepts ISO country codes, as in `Toulouse, FR`.

If the name matches more than one place, the viewer stops and reports
`Ambiguous location: "City, Region, Country", ...` on one line, with one entry
per distinct GeoNames ID. Try a region-qualified name or use coordinates if the
name remains ambiguous. An unmatched name or an unavailable prepared place file
also stops the launch.

### Offline place-name setup

Use a browser to download the three official GeoNames files into one directory:

- [cities1000.zip](https://download.geonames.org/export/dump/cities1000.zip)
- [countryInfo.txt](https://download.geonames.org/export/dump/countryInfo.txt)
- [admin1CodesASCII.txt](https://download.geonames.org/export/dump/admin1CodesASCII.txt)

The `cities1000` extract covers cities with more than 1,000 residents and seats
of administrative divisions through third-level seats (PPLA3). Use coordinates
for places outside that coverage. [GeoNames extract documentation](https://download.geonames.org/export/dump/readme.txt)

If you redistribute the prepared file, credit GeoNames and identify it as a
prepared extract under CC BY 4.0. [GeoNames data](https://www.geonames.org/export/),
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).

From the repository root, prepare the place file and launch the viewer:

```sh
python3 tools/prepare_places.py --source-dir /path/to/geonames-downloads
bin/debug/msc view --catalogue /path/to/catalogue.bin --location 'Toulouse, France'
```

The tool writes and verifies a versioned `places.tsv`. The default path is
`$XDG_DATA_HOME/mystarceiling/locations/places.tsv`, with
`~/.local/share/mystarceiling/locations/places.tsv` as the fallback. Use
`--output FILE` to write the prepared file elsewhere. The viewer reads the
prepared TSV at the default path for name lookup and runs offline.

Version 2 retains the source IANA timezone field for each city. Version 1
remains usable for name lookup and supplies no city zone. Rerun the same
`tools/prepare_places.py` command with the GeoNames inputs to replace a version
1 index with version 2.

### Startup time

The viewer resolves one initial astronomical instant at launch and shows its
sky with the camera aimed at the zenith. Astronomical playback starts running
by default. Twinkle runs on a separate animation clock.

The viewer uses `--time VALUE` first, then the optional quoted `time` string in
`[view]`, then `now`. An explicit `--time now` overrides a saved timestamp.
An invalid selected time stops the launch. The viewer samples `now` once and
displays that instant in the chosen zone.

Use a full Gregorian date in astronomical year numbering, with signed years
from `-9999` through `9999`. Year `0000` is 1 BCE. Separate the date and clock
with `T` or a space. The clock format is `HH:MM[:SS[.fraction]]`, with one to
three fractional digits when present. Append `Z` or a numeric offset in
`±HH:MM` form to specify the offset explicitly. Date-only values and leap-second
values with `:60` are invalid. Quote a value containing a space in the shell.

For wall timestamps, the viewer resolves the zone in this order:

1. A timestamp suffix supplies the offset directly and takes precedence over
   named zones.
2. The IANA ID in `--timezone` or, if absent, the quoted `timezone` string in
   `[view]` supplies the zone.
3. A named observing city supplies its GeoNames zone when available.
4. The computer's zone is the fallback for raw coordinates, a version 1 place
   index or a city whose zone is missing or unavailable in the computer's
   timezone data.

A BCE wall timestamp without a zone uses a proleptic zero-offset convention
outside historical civil time. An explicit offset is also supported for BCE.
For a gap in a named zone, the viewer moves the requested wall time forward by
the actual offset jump, preserving its position within the gap. For example, an
hour jump moves a missing 02:30 to 03:30. When the clock repeats a wall time,
the viewer chooses the earlier instant. Use an explicit offset to select the
other occurrence.

Ordinary stdout reports the effective local start time, the selected zone and
its source, the canonical UTC timestamp and the approximate J2016 sky model.
Copy the UTC timestamp into `--time` to replay the instant independently of local zone
rules. The former fixed instant is
`--time 2016-01-01T00:00:00Z`. The model uses prepared J2016 stellar directions
and approximates UT1 as UTC. It omits nutation and proper-motion propagation
to the requested instant. For instants before the modern UTC era beginning in
1972, startup warns that the reconstruction is qualitative.

### Astronomical playback

`msc view --time-paused=true|false` sets the initial pause state, and
`--time-speed=N` sets the initial rate. Each option overrides its corresponding
optional TOML setting in `[view]`, `time_paused` (boolean) or `time_speed`
(positive 32-bit unsigned integer). The defaults are `false` and `100`.
A speed of `100` is real time, `1` is 0.01×, and `1000` is 10×.
The startup report includes the initial pause state, a speed multiplier such
as `x1`, and the playback direction.

Use optional string values in `[view.keys]` to override individual bindings.
Each value is a single ASCII letter (case-insensitive) or one of the exact
names `"Space"` and `"Escape"`.
Conflicting bindings are rejected before launch, with both actions named.
If an existing playback binding uses a camera default (W, A, S, D, Q or E),
reassign either action in `[view.keys]`.

| Action in `[view.keys]` | Default | Effect |
| --- | --- | --- |
| `pause_time` | `"K"` | Toggle astronomical pause. Twinkle continues. |
| `slower_time` | `"J"` | Tap to divide the rate by 1.05. Hold to progressively slow down. |
| `faster_time` | `"L"` | Tap to multiply the rate by 1.05. Hold to progressively speed up. |
| `reverse_time` | `"I"` | Reverse astronomical playback direction. |
| `picture_mode` | `"Space"` | Hold the current camera view and freeze both clocks. Leaving picture mode restores the previous astronomical mode and resumes twinkle. |
| `close` | `"Escape"` | Close the viewer. |
| `look_up` | `"W"` | Aim toward the north celestial pole. |
| `look_left` | `"A"` | Turn left around the celestial axis at fixed declination. |
| `look_down` | `"S"` | Aim toward the south celestial pole. |
| `look_right` | `"D"` | Turn right around the celestial axis at fixed declination. |
| `zoom_out` | `"Q"` | Widen the vertical field of view. |
| `zoom_in` | `"E"` | Narrow the vertical field of view. |

J and L keep the rate between 1% and 4,294,967,295%. The tap takes effect
immediately. A hold begins changing the rate further after 150 ms, and
releasing the key keeps the resulting rate. The hold applies a quadratic
multiplier for L and its reciprocal for J, integrated over real elapsed time.
The viewer can hold a fractional percentage after an adjustment. CLI and TOML
still accept integer percentages for the starting rate. These controls can
adjust the rate while astronomical time is paused. Picture mode locks camera and playback
controls until it is exited. Key release, focus loss and window minimization
end active holds. Entering picture mode clears the holds before any subsequent
resume.

The viewer prepares local east, north and up directions at the startup instant
and uploads the loaded stars once, including stars below the startup horizon.
Each frame uses a shared rotation about the celestial pole at the fixed
observer to advance or reverse the sky. The OpenGL shader applies the rotation
before the camera transform and projection. Stars can rise or set during
playback using the same uploaded catalogue.

The terminal status line shows the current sky time in UTC, playback state,
rate and direction, camera azimuth, elevation and vertical field of view in
degrees, and the latest key feedback. The line refreshes in place using
carriage returns and counts consecutive presses of the same key. OS-generated
key repeats do not count as presses. Redirected stdout
contains the startup summary and one line per handled key press. Viewer stdout
is available with diagnostic logging disabled.

The window title shows the displayed UTC instant and the current playback
state, rate and direction. Astronomical pause holds the rotation while twinkle
continues. Picture mode holds both clocks and resumes the previous mode without
counting the time spent frozen.

Playback pauses at the ends of the supported UTC range, from
`-9999-01-01T00:00:00Z` through `9999-12-31T23:59:59.999Z`. Reverse direction
and resume to move away from an endpoint. The viewer's default twinkle strength
increases by 15% relative to the previous viewer default. The existing benchmark
workload uses its established twinkle baseline.

### Camera and zoom

The camera starts at the zenith with east to the right, north at the top and
a 90° vertical field of view. Azimuth runs clockwise from local north and
elevation is measured above the geometric horizon. At zenith or nadir, where
azimuth is undefined, the display reports 0°. W and S change the aim’s
celestial declination and stop at either pole. A and D turn around the
celestial axis at fixed declination. The aim moves less for the same turn near
the poles. At a pole, A and D rotate the screen around the centered pole,
including while W or S is held against the stop. Holding only the outward
vertical key leaves the view fixed. W and S cancel vertical movement while
both are held, even at a pole. With the outward key released, an inward tap
moves away immediately along the current meridian. The horizon can tilt as
the camera turns. Tap for a small pan at the default field of view and a finer
step at higher zoom.
A zoom tap divides or multiplies the focal scale by 1.05. Holds begin after
150 ms and ramp smoothly over 650 ms. Diagonal and cardinal pans share a
60° per second ceiling, scaled down for a pan gesture begun at higher zoom.

The rectilinear perspective keeps vertical field of view between 0.1° and 120°.
Resizing changes the horizontal field of view with the framebuffer aspect
ratio and preserves the vertical field of view. The camera maps direction to
screen position by dividing the right and up components by the forward
component and applying the lens scale. Perspective stretches angular distances
toward the edges of a wide view. The GPU clips at the viewport and rejects
camera-forward components at or below four binary32 epsilons.

The preview shows directions below the geometric horizon and has no ground
occluder. Zenith startup retains the prior visible hemisphere because the
camera initially looks along local Up. The viewer uses the same twinkle
strength at every elevation, including below the geometric horizon. Individual
stars still have distinct twinkle patterns.

The initial G-like cutoff is the smaller of 6 and the faintest eligible
loaded magnitude. As the vertical field narrows from 90° to 0.1°, the cutoff
interpolates in log focal scale toward the faintest loaded magnitude. Newly
admitted faint stars use a compressed brightness range from display G=6
through at most display G=8. This display preview preserves the loaded
quantity, catalogue photometry and colour inputs. For an ordered resident
buffer, the star draw skips batches that are entirely fainter than the
current display cutoff. The final batch still uses the per-star shader
cutoff. A future illumination pass can use the full resident data and its
own rules for which sources contribute light. Camera controls work while
astronomical time is paused.

## Command interface

The owner accepted `msc view`, `msc catalogue build`, `msc catalogue info`,
`msc --help` and `msc --version`. Source options are
`--gaia` and `--hipparcos`, matching the `gaia` and `hipparcos` keys in `[sources]`.
This accepts the interface direction, not implementation.

The executable supports `msc view`, `msc catalogue build`, `msc catalogue info`,
help and version. The former positional source-building launcher is removed.
Build/info use the same strict configuration and temporary override path as view.

User-facing help and runtime output use product terms rather than milestone
names. Milestone names remain appropriate in development documentation.

## Catalogue controls

Implemented part-1 behavior: normal visualization consumes
prepared runtime data. Acquisition, normalization and binary regeneration are
separate explicit commands; launching must not rebuild the binary.

Catalogue builds write a temporary file in the target's **same directory**,
finish and check writing/closing, and check its structure, records and ordering
before publication. Failure removes the temporary file during normal cleanup
and preserves the previous catalogue. Existing targets require `--force`;
the destination must not overwrite either input source.
Building capacity is an integer of at least 64 and defaults to 128 000 in
a fresh configuration. Viewing quantity has its own setting. Existing source parsers skip unusable rows; retain that policy
with aggregate warnings. File-level failures stop the build.
A requested build capacity is **exact**: insufficient usable input is
an error, superseding the earlier upper-bound-with-warning proposal. Report the
requested and available counts. When a valid alternative is known, show an
otherwise-identical corrected command; never suggest a quantity below 64 or claim
an exact maximum before consuming enough input to establish it. Give advice for
the actual failure only, without universal guesses or echoing secrets to stdout.
Only a command that consumes a source opens it. Log destinations cannot alias
sources, the binary or the configuration. Build destinations also cannot overwrite
the configuration.

Fresh configurations set the viewing quantity to 128 000. A quantity-only
launch reads exactly that many records from the catalogue prefix. It requires
`64 <= quantity <= available_count`, and the CLI quantity overrides TOML
before that validation.

`--magnitude` overrides the optional numeric `[view].magnitude` setting. The
cutoff is a finite G-like apparent magnitude. All records at the cutoff qualify.
The reader follows the brightness-ordered prepared file and stops at the
first fainter record, the quantity cap, or the end of the file. In this mode,
quantity defaults to 128 000 if unset and the selected prefix may be smaller
than 64 records or empty. The startup report shows the limit reached, the
number loaded and the number geometrically above the horizon. Deep zoom can
reveal fainter records within the loaded prefix.

Owner selection change, 2026-10-24: building gives usable Hipparcos records
priority, then fills the exact remaining capacity from the ordered Gaia source.
If Hipparcos alone fills capacity, keep its brightest N and do not open Gaia.
This supersedes global brightest-N membership across both sources. The selected
records are still sorted by G-like magnitude, catalogue and native ID before
storage, independently of camera, time and view visibility.
Quantity selects the first N records of this brightness-ordered prepared
catalogue. The [display cutoff](#camera-and-zoom) filters that loaded prefix
and deepens with zoom, bounded by the faintest eligible loaded record.
Any future explicit `all` syntax remains undecided; missing quantity is not
implicit `all`.
Quantity bounds work, not the need for later measured scaling evidence.

The bounded 2026-10-28 bright-source repair retains native fallbacks with
published Gaia preference/exclusion evidence. Unconditional fallbacks reserve
capacity first; preferences require inspection of a bounded Gaia prefix and are
honoured only when the linked source survives the final selection. If
unconditional fallbacks already fill capacity, Gaia is not opened. Otherwise,
prefix/exclusion resolution can ultimately fill capacity entirely with native
fallbacks. This extends the preparation boundary without changing view quantity,
exact capacity or Hipparcos-first priority. See the canonical
[bright-source policy](../hipparcos2-datasets.md#implemented-preparation-policy).

The owner accepted prefix-only viewing validation: check the header, complete
file length and requested count before allocating for and decoding only the
requested records. The complete file must match the header's total count
(`32 + count * 68` bytes in version 3), independently of the viewing quantity.
Catalogue building establishes brightness ordering within the stored selection;
viewing does not re-sort or scan the unused tail to re-establish it. Prefix
loading does not claim to check unconsumed records.

`catalogue info` reports the resolved catalogue path, stored record count and
file size in bytes. Records are stars stored in the binary, independently of
viewing quantity. The accepted output is:

```text
Catalogue: /path/to/catalogue.bin
Records: 4096
File size: 278560 bytes (0.000279 GB)
```

The byte count is exact. GB means 1,000,000,000 bytes. Use ordinary decimal
notation with three decimal places at or above 0.001 GB; below that, retain
leading zeros and three significant digits so a nonempty catalogue never rounds
to zero GB. Format/schema identifiers remain internal compatibility checks in
the binary header and are not displayed by info. It reads the header and checks
file length without scanning the records.
Slice 1 has no public validation command or status, content hashing, saved
verification records, or associated configuration/dependency. Building must
succeed with a complete, correct catalogue or fail before publication.
Magnitude-range and spatial build filters remain future ideas.

## Launch configuration

Commands that use configuration check the chosen TOML path. An invalid file or
a missing required field is an error. If the file is absent, the application
generates it with initial defaults. CLI values override TOML for that launch,
including the first run. Existing files are preserved and generated files contain
the defaults.

The required viewer/catalogue schema contains `catalogue.path`, `catalogue.capacity`,
`sources.gaia`, `sources.hipparcos`, `view.quantity`, `logging.file` and
`logging.level`; see the [configuration example](#configuration-example).
`view.location`, `view.time` and `view.timezone` are optional strings.
`view.magnitude` is an optional number. A magnitude-aware launch may omit
`view.quantity` and use the 128 000 cap.
Playback settings and key bindings are also optional. CLI
overrides are `--gaia`, `--hipparcos` and `--capacity` for building,
`--quantity`, `--magnitude`, `--location`, `--time`, `--timezone`, `--time-paused` and
`--time-speed` for viewing, and
`--catalogue` (alias `--path`) for each command.
Building creates missing destination parent directories and the binary file.

Unknown TOML keys and logging levels are errors naming the invalid setting.
Validate the complete TOML structure (including required fields and types), then
apply CLI overrides before validating effective command settings. In particular,
a saved quantity exceeding the opened catalogue count may be overridden by a
valid CLI quantity; a missing required TOML field still fails.

Automatic user configuration discovery and an explicit config-path override are
accepted direction. Linux honors `XDG_CONFIG_HOME`, falling back to `~/.config`.
To avoid collisions with the short name `msc`, the owner approved
`mystarceiling/config.toml` beneath that directory. Windows `APPDATA` is a future
portability direction.

The accepted Linux data root is `$XDG_DATA_HOME/mystarceiling`, falling back to
`~/.local/share/mystarceiling`. Its default layout is:

- `catalogue.bin` for the prepared binary
- `sources/gaia-dr3.csv.gz` for Gaia
- `sources/hipparcos2-supplement.csv.gz` for the prepared Hipparcos input
- `locations/places.tsv` for the prepared GeoNames place file

Existing datasets may remain in their current locations and be referenced by
TOML. Accepting this layout does not authorize moving or regenerating them.

### Configuration example

This example includes the defaults for benchmark controls. Replace source and
catalogue paths with local files. Generated paths use the XDG data directory
above; the JSON output uses the platform temporary directory.

```toml
[catalogue]
path = "/absolute/path/to/catalogue.bin"
capacity = 128000
[sources]
gaia = "/absolute/path/to/gaia.csv.gz"
hipparcos = "/absolute/path/to/hipparcos-supplement.csv.gz"
[view]
quantity = 128000
# magnitude = 6.0
# Optional. Prepare the local place file to use a name, or save coordinates.
# location = "Toulouse, France"
# time = "2026-01-15 21:30"
# timezone = "Europe/Paris"
time_paused = false
time_speed = 100
[view.keys]
pause_time = "K"
slower_time = "J"
faster_time = "L"
reverse_time = "I"
picture_mode = "Space"
close = "Escape"
look_up = "W"
look_left = "A"
look_down = "S"
look_right = "D"
zoom_out = "Q"
zoom_in = "E"
[logging]
file = "/tmp/mystarceiling.log"
level = "warning"
[benchmarks]
console_width = 0 # automatic terminal width; fallback 80
formats = ["console", "json"]
json_output = "/tmp/latest.json" # Platform temporary directory by default.
reference_count = 1000000
counts = [] # auto: reference count only
experiments = [] # optional changed-condition cases
memory_budget_mib = 2048
allow_extrapolation = false
compare_threshold_percent = 2.0
# Optional predict = 1500000 and compare = "/path/to/baseline.json" are off when absent.
[benchmarks.framework]
min_time = "0.5s"
min_warmup_time = 0.0
repetitions = 7
filter = ""
enable_random_interleaving = false
dry_run = false
time_unit = ""
perf_counters = []
verbosity = 0
[benchmarks.framework.context]
```

The viewer/catalogue fields listed in the required schema above are mandatory.
The optional `[benchmarks]` table is consumed by `msc_bench`, which requires the
settings it uses.
Existing files are preserved. CLI overrides are temporary. Relative TOML paths
use the config directory; relative CLI paths use the working directory. TOML
strings do not expand environment variables.

See the [benchmark configuration reference](../../CONTRIBUTING.md#rendering-benchmarks)
for output combinations, precedence and optional prediction/comparison settings.

## Logging

Logging means spdlog messages only; command results (including help, version,
build completion and catalogue info) keep their normal terminal output. The owner requires
a configurable destination and level, with the initial level `warning` mapped
to `spdlog::level::warn` (warnings, errors and critical messages).
The startup summary on stdout reports catalogue selection and the geometric
above-horizon count. The live terminal status fits one row and prioritizes
`az`, `el`, and `FOV` when width is limited. It fits the playback multiplier,
UTC time, and key feedback in the remaining space.
Redirected output records handled key presses as separate lines. The renderer
evaluates visibility as the sky rotates.

A nonempty file path directs enabled spdlog messages to that file, creating it if
absent; an empty path uses stdout/stderr. The accepted default is
`/tmp/mystarceiling.log`. Overwrite existing contents when initializing file
logging for a new run; messages within that run accumulate normally. If the file
cannot be opened, report the failure to stderr and stop. This behavior is
implemented for the configured viewer.

## GUI direction

Using a small external GUI library is acceptable. The preferred workflow is one
visualization window with a collapsible settings panel. The panel has no permanent
on-screen button; a keyboard shortcut is an approved secondary access method.
An additional pointer gesture such as double-click remains undecided.

Saving interactive settings remains a future choice; launch configuration follows
the TOML contract above. Recalculation should preserve the existing frame until a
replacement is ready when practical.
Visual controls such as magnitude/exposure and camera movement can update live;
astronomical or catalogue changes can use Apply. Exact behavior remains
context-dependent rather than one universal rule.

With a valid location, catalogue and configuration, `msc view` opens the
[animated viewer](stellar-appearance-trial.md). Both `--appearance-trial` and
`--animation-trial` reject during CLI parsing, before configuration creation or
reading, logging setup, catalogue reading or window launch. No alias, toggle or
replacement setting exists. The former static renderer is removed.
On 2026-10-27 the owner rejected extra appearance options and tuning shortcuts.
The [viewer bindings](#astronomical-playback) include picture mode and window
close. Window resizing remains available. The [camera and zoom](#camera-and-zoom)
reference describes fields of view and the display cutoff.
A possible later JSON customization mechanism is
[deferred for discussion](../todo.md#later-customization).

## Milestone boundary

The accepted M5 closeout scope is an approximate J2016 preview with a fixed
observer per launch, replayable startup time, interactive playback, and an
independent camera and zoom. Prepared J2016 directions rotate with the
requested instant. The model approximates UT1 as UTC and omits nutation and
proper-motion propagation from J2016 to the viewing date. The accepted
timestamp range describes input and playback support. Numerical angular
error over declared test windows belongs to the
[M6 accuracy work](https://github.com/users/bymedeu/projects/5?pane=issue&itemId=356887144).

The optional launch magnitude limit selects loaded records. Zoom changes
which loaded stars are drawn in the preview and preserves their catalogue
magnitudes and colours. The sorted-prefix draw optimization applies to
the preview cutoff. Condition-dependent detectability and the contribution
of faint light belong to the future lighting plan.

Live relocation and time seeking remain deferred. Future observer changes
should preserve camera orientation relative to the local ground. See the
[Project roadmap](https://github.com/users/bymedeu/projects/5).

M2 follows the owner-approved [four-part sequence](../milestones/m2-ceiling-appearance.md#approved-sequence).
Useful bounded inspection/projection remains to agree. Screenshot
export is optional. A brightness slider is not exposure integration.

Long-exposure simulation remains an ambition in conditional M11 backlog, without
a mandatory date or full-model release promise. A bounded visible-light prototype should integrate
over time mathematically and be physically motivated and validated for its
bounded model. Tracked/fixed cameras, optics, sensor, atmosphere/background and
filter responses remain separate open choices. Full IR requires additional data
and wavelength/sensor/filter models; current G/BP-RP or RGB cannot supply it.
See [appearance and data limits](ceiling-product-output.md#appearance-exposure-and-data-limits).
