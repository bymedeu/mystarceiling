# Project todo list

Active work and requirements live in the [GitHub Project](https://github.com/users/bymedeu/projects/5).
Read the relevant card first; use this page only for the specific historical or
technical evidence it links. Do not load this full page for every task.

Owner decisions recorded on 2026-10-25 and updated through 2026-12-10. This list
records completed bounded work and planned follow-up. Open tasks do not select
implementation tooling.

## M4 Project documentation

- [ ] Complete M4 project documentation after M3 benchmarking and before M5
  observer/time/camera work.
  Consolidate the working setup/build instructions, CLI/configuration usage,
  catalogue preparation and data conventions, core/rendering boundaries, and
  accepted approximation limits. Use the implemented M2 behaviour as the baseline.
- [ ] Agree the documentation structure and publishing/tooling approach during
  that phase. No Doxygen, MkDocs, hosting or other framework is selected yet.

This is M4, a dedicated documentation pass without a separately assigned date.
The revised scope has not been used to recalculate the existing dated estimates.
Focused decision records and basic
usage instructions continue to be maintained while M2 is implemented.

## Later accuracy work

- [ ] Consider the optional [colour-conversion refinements](decisions/ceiling-product-output.md#deferred-accuracy-work)
  after M2, if their visible benefit justifies the effort. No calibration campaign
  or richer-spectra acquisition is required to finish M2.
- [ ] Quantify angular position error for the approximate J2016 preview in
  [M6](https://github.com/users/bymedeu/projects/5?pane=issue&itemId=356887144).
  More complete astrometry remains a separate choice.

The [accepted catalogue preparation decision](decisions/ceiling-product-output.md#accepted-catalogue-preparation--2026-10-25)
is the canonical record of the current approximations and remaining design details.

## Animation validation and scaling

- [x] Promote the [animated viewer](decisions/stellar-appearance-trial.md) to plain
  `msc view`, removing the experimental flag and static alternative. The owner
  provisionally accepted the algorithm as good for now on 2026-10-28.
- [x] Adopt the owner-approved stronger native comparison as the ×1 baseline,
  with a bounded visual response and 30 fps ceiling. Remove temporary comparison
  controls and guides; see the [current model](decisions/stellar-appearance-trial.md).
- [x] Build the first bounded [M3 developer executable](milestones/m3-benchmarking.md)
  with Google Benchmark: 1M/4M coordinate batches, shared scintillation preparation,
  complete offscreen rendering and console/JSON output with reproducible context.
- [x] Add separate 1M/4M star/display pass timing cases while retaining the
  complete-render baseline; see the [M3 measurement contract](milestones/m3-benchmarking.md#slice-2--production-render-pass-attribution).
- [x] Add 12/24-ray rendering cases against the four-ray reference at 1M/4M,
  plus filter-aware active/completed case counters. See [slice 3](milestones/m3-benchmarking.md#slice-3--ray-profile-scaling).
- [x] Complete combined validation of the authorized two-case
  [slice 4 twinkle-identity experiment](milestones/m3-benchmarking.md#slice-4--twinkle-identity-experiment)
  and CPU throughput/readability changes. Retain the matched production pass
  reference; unit gain measures render sensitivity, not additive twinkle cost.
- [ ] Complete combined validation of [slice 5 count sweeps and scaling analysis](milestones/m3-benchmarking.md#slice-5--count-sweeps-and-scaling-analysis),
  including reference-only duration/rate tables, legend and optional estimates.
- [ ] Extend M3 with controlled GPU experiments, pipeline/memory measurements, broader
  workloads, measured memory use and controlled before/after comparisons. Keep
  loaded/submitted/visible counts distinct.
- [ ] Use and extend that suite in M6 for high usage and measured optimization.
  Workload size is not fixed at 1M; former M7 (superseded numbering) is folded
  into current M6. Preserve bounded memory and the accepted appearance when
  increasing workload.
- [ ] Compare any selected optimization against the accepted reference, preserving
  deterministic phase, frame averaging, colour, combined faint light and edge
  contributions. No new culling, tier or caching strategy is selected here.

- [x] Retain the offscreen shader/core and display regression checks for M2,
  including signed frame-averaging weights, changing frames and freeze/resume.
  Run the opt-in [headless renderer checks](../CONTRIBUTING.md#headless-renderer-regression-checks);
  unsupported context providers are reported as skips, not validation passes.
- [x] Make optional headless leak checks pass with leak detection enabled using
  a test-only Mesa portable-path override. Retain the
  [workaround evidence and default-driver limitation](decisions/stellar-appearance-trial.md#headless-leak-check-workaround--2026-10-31).
- [ ] Format the two Gaia Python files together with a focused acquisition-function
  refactor, preserving the existing recovery/checkpoint behavior and physical-length
  limit; see the [audit finding](decisions/stellar-appearance-trial.md#headless-leak-check-workaround--2026-10-31).
- [ ] Revisit extreme-uptime phase/midpoint precision before claiming long-time
  averaging accuracy. The independent review found midpoint rounding at 1e12
  animation seconds; that is separate from astronomical epoch/time handling.

## Later customization

- [ ] Discuss JSON-based appearance/behaviour customization
  after the current visual behaviour is settled. This is a possible later option;
  no schema, parser, persistence mechanism or implementation is selected. Do not
  add appearance-tuning keys to the current configuration as part of the viewer
  promotion.

## Bright-source coverage

- [x] Repair the observed-minimum-G supplementation gap under the owner's bounded
  2026-10-28 authorization: inclusive estimated-G<=6 candidates, published-match
  evidence, fallbacks resolved against actual selected output, fresh retained raw
  source and verified runtime rebuild. See the
  [policy and measured result](hipparcos2-datasets.md#verified-result-run-20261028t194241299001z).
- [ ] Revisit completeness/component identity and photometric disagreements only
  within a separately agreed accuracy scope. Current fit limits, probabilistic
  matches and normal capacity truncation remain explicit limitations.

## Camera and perceived colour

- [x] Implement [M5 camera movement and zoom](decisions/application-controls.md#camera-and-zoom)
  with declared projection and orientation, independently of astronomical time.
- [x] Implement initial [faint-star desaturation](decisions/stellar-colour.md#faint-star-desaturation--2026-10-31)
  toward grey while preserving catalogue RGB and linear luminance. The current
  magnitude proxy is a visual approximation; future condition-dependent visibility
  remains a separately scoped model.

## Optional extensions

M8–M13 remain conditional in the [canonical roadmap](https://github.com/users/bymedeu/projects/5).
M8 covers a justified CUDA comparison; M9 covers planets, satellites and ordinary
meteors/shooting stars. M10 covers deterministic synthetic JSON and a separate
behavior/settings JSON contract, M11 long exposure, M12 strongly affecting
illumination, and M13 clouds. JSON schemas, data providers, illumination models
and optional scheduling remain to discuss; these are not delivery promises.
