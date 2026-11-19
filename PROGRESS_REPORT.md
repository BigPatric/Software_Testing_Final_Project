# Progress Report (Week 1)

Target: **parson** (C JSON library), commit `ec53fb6`. Method: AFL++ + ASan, coverage via llvm-cov.

## Done
| Area | Result |
|---|---|
| Toolchain | Docker image `aflplusplus/aflplusplus` pinned by digest (Ubuntu 24.04, AFL++ 5.04a, LLVM 20.1.2). `llvm-cov` and `llvm-profdata` match the compiler. Reasons in `DECISION.md`. |
| Scripts | `docker/Dockerfile`, `run.sh` (container launcher, CPU pinning, non-root user), `build.sh` (builds `fuzz_asan` and `fuzz_cov`), `coverage.sh` (replay a queue, report, HTML). |
| Harness | `harness/fuzz_parse.c` covers nearly all of parson's public API (98.6% of functions). Byte 0 is a flags byte that selects options. `feed_strings()` passes fuzz-derived strings (raw input, tree keys and values) to `init_string*`, `set_string*`, `dotset_string*`, `append_string*` and `replace_string*`, which reaches the UTF-8 validator. The same source builds with `afl-clang-fast` (persistent mode) or plain clang (replay). |
| Seeds | Readable JSON in `seeds/` (7 files, 5 of them themed: strings/escapes, numbers, nesting, dotted keys, comments). `tools/make_corpus.sh` generates `corpus/` (21 files: 3 flag variants per seed). |
| Pilot 1 | Old harness, 5 min, 1 core: 5.05M execs (~16.8k/s), 720 queue entries, **0 crashes, 0 hangs**. |
| Pilot 2 | New harness, 10 min, 1 core: 8.54M execs (~14.2k/s), 899 queue entries, 38 cycles, stability 99.17%, **0 crashes, 0 hangs**. |

## Coverage of parson.c
| Stage | Lines | Branches |
|---|---|---|
| Old 2-line harness, 30 s | 42.7% | 50.9% |
| New harness, 6 seeds | 72.7% | 56.9% |
| 7 seeds, no fuzzing | 76.2% | 63.4% |
| After pilot 1 (5 min, old harness) | 82.4% | 80.5% |
| 7 seeds, UTF-8 harness fix, no fuzzing | 77.4% | 66.1% |
| After pilot 2 (10 min, new harness) | **84.8%** | **84.8%** |

Pilot 2 also reaches 90.6% of regions and 98.6% of functions. The two pilots differ in both length and harness, so the gain cannot be assigned to either change alone.

Reports are in `cov/pilot1/` and `cov/pilot2/` (`report.txt`, `html/index.html`). Both directories are gitignored.

## Gaps
1. **Fixed:** the UTF-8 validator (`verify_utf8_sequence`, `is_valid_utf8`) never saw multibyte input because the harness passed only fixed ASCII strings. With `feed_strings()` it runs on both valid and invalid input. In pilot 2 the invalid-sequence branches ran thousands of times (for example `is_valid_utf8` returned false 5,530 times), with no ASan errors.
2. **Needs fault injection (optional):** `fopen`/`fread` failures and `malloc` failure returns. These make up most of the remaining 309 uncovered lines (181 uncovered branches).
3. **Speed cost:** execs/sec fell from ~16.8k to ~14.2k because each input does more work.

## Decisions (`DECISION.md`)
- Docker with a pinned image digest.
- parson is cloned by hand and pinned by `PARSON_VERSION` (documentation only, no submodule).
- Flags-byte technique in the harness (a harness design, not an AFL++ feature).
- Readable `seeds/` with a generated, gitignored `corpus/`.

## Commits
`10fc3c9` DECISION.md · `263e14f` Docker, harness, coverage scripts · `9c0e147` extended harness · `50efcfd` decisions · `44ee42c` seeds/ + generator · `3232a11` docstrings · `f5834d5` `feed_strings()` and the 5 themed seeds

## Uncommitted
- `PROGRESS_REPORT.md` (this file)
- `test-edge-cases.json` (user's reference file; not used directly as a seed)
- `.vscode/`

## Caveats
- All figures come from single short runs (30 s to 10 min). They show the pipeline works. They are not the 5-run baseline the proposal requires.
- Zero crashes in 15 minutes of total pilot time says little about parson's safety.
- "Most of the remaining uncovered lines need fault injection" is my reading of the pilot 2 coverage output, not a line-by-line count.
- The Week 1 plan is done. Setup and the harness are ahead of the Week 2 plan, and we have a first pilot report from Week 3.

## Next
1. Inspect the remaining uncovered lines in `cov/pilot2/html/` and decide whether fault injection is worth adding.
2. Optionally add seeds for the gaps (more invalid UTF-8, top-level scalars).
3. Longer runs, then the final 5-run campaigns with a fixed time budget.
