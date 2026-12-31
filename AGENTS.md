# MyStarCeiling repository guide

## Start with the active task

The [GitHub Project](https://github.com/users/bymedeu/projects/5) is the canonical
roadmap, requirements and task-status record. Open the relevant milestone view
and card; follow only the sources needed for that task. Do not load every local
roadmap, milestone or development-history file by default.

Inspect the working tree before changing files. Source/tests establish what is
implemented; Project cards distinguish proposed, accepted, local, merged and
released work. Preserve unrelated edits and never claim unperformed validation.
Update the relevant cards when requirements, code or validation change. Keep
technical acceptance criteria and proof links there, without private context.

## Read on demand

| Work | Required focused reference |
| --- | --- |
| Build, checks, Git/CI | [CONTRIBUTING.md](CONTRIBUTING.md), current workflow |
| C++ ownership, includes, tests, documentation | Relevant section of [engineering contracts](docs/engineering-contract.md) |
| Astronomy, time, scene, projection, architecture | Relevant section of [product contracts](docs/product-contract.md) and linked decision |
| Rendering pipeline and dispatch | [Rendering flow](docs/architecture/rendering-flow.md) and linked source/tests |
| Benchmarks | Active M3 Project card, relevant [measurement-contract section](docs/milestones/m3-benchmarking.md), source/tests |
| Catalogue/data preparation | Relevant dataset/decision page in [docs index](docs/README.md) |
| Current capabilities/usage | [README.md](README.md) |

## Always preserve

- C++26; explicit ownership, RAII and strong units/conventions. Prefer simple
  standard-library solutions and measured optimization.
- Direct includes, private implementation headers, mirrored test modules.
- Correctness and numerical tolerances justified by the model; distinguish
  kernel, pipeline and profiler evidence. Planned bytes are not measured RSS.
- Offline runtime; no hidden catalogue downloads or giant raw datasets in Git.
- Topic branches and ordinary review; no direct main pushes, history rewriting,
  blanket suppressions or weakened quality checks. Commit only authorized work.
- Keep public documentation focused on technical decisions and verification.
- Future features are not implemented facts. Do not introduce algorithms,
  acceleration or architectural scope beyond the approved task.

The focused contracts remain binding where relevant. Read the necessary sections
rather than their full contents. Historical notes are evidence, not the backlog.
