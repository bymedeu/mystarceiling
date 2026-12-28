# Product and scientific contracts

Read only the section relevant to the active Project card. These contracts
distinguish design direction from implemented capability. The [Project roadmap](https://github.com/users/bymedeu/projects/5)
tracks scope/status; source and tests establish current behaviour.

## MyStarCeiling Product Model

Keep three concepts independent.

### Reconstructed Sky

A reconstructed sky uses explicit observer and time parameters. Those may come
from input, configuration, or random selection. Randomly selecting the parameters
does not make the underlying sky synthetic.

### Synthetic Sky

A synthetic sky creates an artificial stellar distribution. It must accept a seed
so the result is reproducible, testable, exportable, and shareable.

### Modifications

Modifications are a separate layer that may apply to reconstructed or synthetic
skies. They may alter magnitude, exposure, visibility, color, twinkle, object
membership, artistic layout, or add events such as shooting stars. The source
state and each modification must remain distinguishable. Never label an artistic
change as an astronomical observation.

## MyStarCeiling Time Model

The eventual clock may support a fixed instant, real-time progression, pause,
slowdown, acceleration, safe reverse time, natural day/night cycles, permanent
night, and artistic schedules.

Astronomical time, simulation time, wall-clock time, and animation time are
different concepts. Do not hide or mix them in an ambiguous scalar.

## Canonical Scene and Consumers

The astronomy and simulation layers must not use pixels as their primary output.
Their canonical output is a snapshot or stream of structured celestial-object
records.

Potential record information includes a stable identifier and kind, catalog
provenance, celestial/world direction, projected position, known distance,
apparent magnitude and display intensity, photometric color data, visibility and
clipping, uncertainty or quality, and modification/animation state. This is a set
of design questions, not a schema to copy without justification.

Potential consumers include:

- an interactive screen renderer;
- a high-resolution offline renderer;
- CSV or JSON export;
- compact binary snapshots or live streams;
- SVG or installation plans;
- future optical-fibre or LED hardware.

Readable interchange and efficient runtime representations have different needs.
Do not force one data structure or serialization format to serve both without
evidence.

## Astronomy and Accuracy

Begin from a curated Gaia-derived catalog, with Hipparcos or other catalogs where
they add useful data. Position estimates may use reference-epoch position,
parallax, proper motion, radial velocity, photometry, and uncertainty/quality
fields.

Aim for the most accurate result justified by available data, not unqualified
exactness. Nearby dates can be validated more strongly than times hundreds of
thousands of years from the catalog epoch. Long-range reconstruction must state
the model, missing data, propagated uncertainty, and physical limitations. A
linear-motion estimate is not a Galactic orbit model.

IAU SOFA or ERFA can provide authoritative reference behavior for standard
astronomical transformations. Selected mathematics may be reimplemented for
learning and optimization, but validate it against trusted values or tools such as
SOFA/ERFA and Stellarium.

Before adopting an external library, explain:

- the exact problem it solves;
- conventions and units;
- promised accuracy;
- tests at the project boundary;
- why an in-house alternative is not presently worthwhile.

The Milky Way emerging from catalog density, magnitude handling, and exposure is a
hypothesis to test, not a guarantee. Account for catalog selection effects, dust,
unresolved light, and rendering choices.

## Projection and Rendering

Keep the celestial scene distinct from its projection onto a display or ceiling.
Possible views include an observer's partial sky, a full-sky/fisheye view, a
rectangular crop, and an artistically optimized ceiling layout. Every projection
must document coordinates, orientation, clipping, distortion, and units.

Rendering follows a validated non-graphical core. Glow, exposure, color,
point-spread behavior, dynamic range, and display calibration are rendering
problems, not secret changes to astronomical magnitude. Introduce OpenGL, shaders,
or another graphics stack when the scene can be validated, and choose technology
for project needs rather than novelty.

## Architecture Direction

Preserve conceptual boundaries among:

- catalog ingestion and normalized data;
- mathematics, units, and coordinate systems;
- astronomical and simulation time;
- observer and environment state;
- celestial-state estimation;
- modifications and procedural events;
- projection;
- snapshots or streams;
- renderers and exporters;
- configuration and application orchestration.

These boundaries do not require one class, directory, or library per noun. Derive
the concrete decomposition from dependencies, invariants, testability, and likely
change. The astronomy engine must work without a graphical window. Linux is the
primary platform; Windows portability is a later preference.
