# Engineering contracts

Read the sections relevant to the change. [CONTRIBUTING.md](../CONTRIBUTING.md)
is the canonical toolchain and quality-command reference. Track work in the
[Project roadmap](https://github.com/users/bymedeu/projects/5).

## C++ Engineering Standards

The baseline is C++26. Prefer:

- explicit ownership;
- RAII and the rule of zero;
- value semantics where appropriate;
- narrow invariant-preserving interfaces;
- strong types for units and coordinate frames;
- standard-library facilities before custom equivalents;
- immutable data when mutation has no clear owner;
- compile-time guarantees when they improve clarity;
- measured optimization.

Raw owning pointers, shared ownership, inheritance, design patterns, macros,
singletons, global mutable state, and template metaprogramming require specific
justification; they are not defaults.

For every important type, ask:

- What invariant does it preserve?
- Who owns each resource?
- Is it copyable, movable, both, or neither, and why?
- Which lifetimes appear in the interface?
- Can a view outlive its source?
- Are units and coordinate frames unambiguous?
- Is mutation necessary and visibly owned?

For each pipeline, ask about time and memory complexity, access patterns, target
throughput, behavior at 10× and 100× catalog sizes, frame-invariant work, and
whether bottlenecks are measured or imagined.

Formatting is enforced with `clang-format`.

### Scalability and Acceleration

Record enough context to reproduce performance results: dataset size, hardware,
compiler, build configuration, workload, loading time, memory consumption,
bottlenecks, and numerical precision.

Consider data layout, allocations, cache behavior, vectorization, concurrency,
synchronization, contention, numeric representation, and—only when relevant—CPU/
GPU transfer, launch, and synchronization costs.

Introduce CUDA, GPU compute, or compute shaders only after profiling reveals a
real parallel bottleneck and the likely benefit justifies transfer costs,
complexity, and maintenance. Retain a correct CPU baseline for comparison and
validation.

## MyStarCeiling Testing and Evidence

Testing is part of design. Use the appropriate combination of:

- unit tests for mathematical and domain invariants;
- property tests for transformations and generated data;
- reference-value tests against authoritative astronomy sources;
- round-trip and serialization tests;
- integration tests for complete scene generation;
- deterministic tests for seeded skies;
- visual regression tests after rendering exists;
- benchmarks for ingestion, updates, projection, and export;
- sanitizers and static analysis for memory and undefined behavior.

Numerical tolerances must come from the problem and model, not arbitrary values
chosen to make a test pass. Explain what each important test guarantees and
how it could fail.

## MyStarCeiling Data Policy

Do not commit an unfiltered multi-billion-row Gaia release.

The repository may contain small deterministic fixtures, a documented curated
catalog when size and licensing permit it, provenance/schema metadata, checksums
and versions, and a reproducible download/conversion command.

Keep raw source data, normalized runtime data, and test fixtures distinct. Every
derived catalog should record its source release, query/filter, conversion version,
units, and license requirements.

The product is offline-first. Network access may be used by an explicit data
update command, never as a hidden runtime dependency.

## Quality and Git workflow

Use topic branches, Conventional Commits and pull requests. Do not push directly
to `main`, bypass quality checks or rewrite history.
[CONTRIBUTING.md](../CONTRIBUTING.md) is the canonical quality-rules reference; inspect
it and the current CI configuration before relying on a historical description
of checks or enforcement.

Preserve readability: do not game metrics, add blanket suppressions or exclude
legacy first-party code to bypass checks. Exclude generated/build artifacts and
vendor dependencies where the canonical rules specify.

Make one atomic Git commit for each logical change when committing authorized
work. Stage only relevant files or hunks, inspect the staged diff, run appropriate
verification and preserve unrelated working-tree changes. Each commit should
express one reviewable reason.

## Documentation discipline

Use the [Project roadmap](https://github.com/users/bymedeu/projects/5) for
milestone scope, dependencies and pending work. Local technical records describe
contracts and evidence; they do not duplicate the active backlog.

Documentation consumes scarce reader attention. Record durable useful decisions,
contracts, reproducibility metadata, correctness/performance evidence and material
limitations; do not create exhaustive chat history or operational transcripts.
Public technical information belongs in focused files under `docs/`. Keep
personal direction and planning outside the public repository. Keep one canonical
record per subject and link to it instead of copying facts across notes. Distinguish verified state,
approved but unimplemented work, recommendations and open questions.

Keep `docs/development-history/YYYY-MM-DD.md` short and nonduplicative: record
only material changes with links to focused records, the decision's status and
the technical rationale. Distinguish approved decisions from proposals. Routine
checks, workflow chatter and intermediate observations need no separate entry.

Acquisition records retain release/source, exact canonical query/selection/order
and continuation rule, script version and reproducible command, limits, final
count/size/date/checksum and verification scope. Aggregate repeated failures by
cause and recovery outcome. Do not require every executed retry/poll/curl command,
job or response body in human Markdown. Detailed per-request debugging belongs
in optional ignored runtime traces, with credentials excluded. Do not archive
noise into another public document. Existing verbose logger code is separate
maintenance scope; a documentation cleanup does not authorize changing it.

## C++ file conventions

For C++ repository work:

- every source and test file directly includes what it uses;
- public project headers under `include/` are included with angle brackets;
- implementation-private headers use quotes;
- avoid unnecessary includes in public headers;
- when a custom type from another namespace is used repeatedly in one file,
  prefer a narrow local `using` declaration to repeated full qualification;
- avoid namespace-wide `using` directives;
- mirror the production module hierarchy under `tests/`, and associate tests
  with the implementation they exercise while retaining integration tests for
  cross-module paths.
