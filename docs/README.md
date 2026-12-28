# MSC documentation

This directory records project objectives, decisions, and supporting evidence.
It is plain Markdown for now; Doxygen and MkDocs integration are deferred.

## Start here

- [Rendering flow](architecture/rendering-flow.md) maps current data, CPU and GPU
  dispatch and records future selection and lighting insertion points.
- [Current project state](project-state.md): implementation evidence,
  milestone summaries, and open technical decisions.
- [Star ceiling and output boundaries](decisions/ceiling-product-output.md):
  current owner priorities, colour/cache proposal, camera/time distinction,
  device flexibility and unselected implementation choices.
- [M2 scope and engineering closeout](milestones/m2-ceiling-appearance.md):
  implemented appearance/data controls, retained checks and remaining limits.
- [M3 benchmarking](milestones/m3-benchmarking.md): accepted measurement goals,
  proposed suite and implementation boundaries.
- [Project todo list](todo.md#m4-project-documentation): M4 documentation after M3
  benchmarking and before M5 observer/time/camera work, plus deferred accuracy work.
- [Record-size accounting](decisions/memory-accounting.md): measured sizeof/alignment,
  memory illustrations and current overlapping lifetimes; not peak RSS.
- [Catalogue integration](decisions/catalogue-integration.md): approved
  Gaia/Hipparcos boundary, Hp/G choices, and Stellarium-derived lessons.
- [Gaia datasets](gaia-datasets.md): current acquisition scope, field review,
  benchmark counts, and storage constraints.
- [Hipparcos-2 supplement](hipparcos2-datasets.md): inclusive estimated-G bright-range
  policy, reproducible acquisition, native fallbacks and published Gaia evidence.
- [Prepared stellar colour](decisions/stellar-colour.md): RGB8 encoding, temperature
  approximations and rendering transfer conventions.
- [Historical M2 animated viewer](decisions/stellar-appearance-trial.md):
  the appearance model, ray profiles, animation, picture mode and scaling limits.
- [Stellar-motion propagation](decisions/stellar-motion.md): selected vector
  model, core boundary, validation, and accuracy limits.
- [Application controls](decisions/application-controls.md): viewer launch and
  keyboard controls, offline place lookup, catalogue selection and the M5 preview boundary.
- [Development history](development-history/README.md): dated engineering
  decisions, rationale, and verification.
- [Objectives and decisions](objectives-and-decisions.md): current direction,
  project-wide direction and dated historical record.
- [Milestone records](milestones/README.md): focused decisions, acceptance
  evidence, and remaining questions for each active or completed milestone.
- [Project roadmap](https://github.com/users/bymedeu/projects/5): active milestone scope and status.
- [Project AGENTS.md](../AGENTS.md): public technical, engineering, quality and
  documentation rules. The project keeps durable technical decisions here so a
  standalone checkout remains understandable.
- [Public overview](../README.md): concise introduction to the project.

## Keeping records useful

Update the relevant decision record when a choice changes. Use dated entries
for significant changes and distinguish decisions, proposals, open questions,
and verified implementation. Record evidence and limitations alongside measured results.

Put milestone-specific decisions in that milestone's record instead of extending
the historical project-wide file indefinitely. Create focused design notes,
benchmark reports, or learning notes only when there is substantive material.
Future notes should link back here and avoid duplicating the project contract.
