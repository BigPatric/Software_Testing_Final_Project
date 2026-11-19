# Progress Report (Week 1)

Target: **parson** (C JSON library), commit `ec53fb6`. Method: AFL++ + ASan, coverage via llvm-cov.

## Done
| Area | Result |
|---|---|
| Toolchain | Docker image `aflplusplus/aflplusplus` pinned by digest (Ubuntu 24.04, AFL++ 5.04a, LLVM 20.1.2). `llvm-cov` and `llvm-profdata` match the compiler. Reasons in `DECISION.md`. |
| Scripts | `docker/Dockerfile`, `run.sh` (container launcher, CPU pinning, non-root user), `build.sh` (builds `fuzz_asan` and `fuzz_cov`), `coverage.sh` (replay a queue, report, HTML). |
| Harness | `harness/fuzz_parse.c` covers nearly all of parson's public API (98.6% of functions). A 3-byte header selects options (flags byte, then a 12-bit `fail_at`). `feed_strings()` passes fuzz-derived strings (raw input, tree keys and values) to `init_string*`, `set_string*`, `dotset_string*`, `append_string*` and `replace_string*`, which reaches the UTF-8 validator. A wrapper allocator fails the Nth parson allocation, and a per-input check aborts on any leaked parson allocation. The same source builds with `afl-clang-fast` (persistent mode) or plain clang (replay). |
| Seeds | Readable JSON in `seeds/` (7 files, 5 of them themed: strings/escapes, numbers, nesting, dotted keys, comments). `tools/make_corpus.sh` generates `corpus/` (35 files: 5 headers per seed). |
| Pilot 1 | Old harness, 5 min, 1 core: 5.05M execs (~16.8k/s), 720 queue entries, **0 crashes, 0 hangs**. |
| Pilot 2 | New harness, 10 min, 1 core: 8.54M execs (~14.2k/s), 899 queue entries, 38 cycles, stability 99.17%, **0 crashes, 0 hangs**. |
| Pilot 3 | Fault injection and leak check, 10 min, 1 core: 9.44M execs (~15.7k/s), 890 queue entries, 49 cycles, stability 99.64%, **0 crashes, 0 hangs**. |

## Coverage of parson.c
| Stage | Lines | Branches |
|---|---|---|
| Old 2-line harness, 30 s | 42.7% | 50.9% |
| New harness, 6 seeds | 72.7% | 56.9% |
| 7 seeds, no fuzzing | 76.2% | 63.4% |
| After pilot 1 (5 min, old harness) | 82.4% | 80.5% |
| 7 seeds, UTF-8 harness fix, no fuzzing | 77.4% | 66.1% |
| After pilot 2 (10 min, new harness) | 84.8% | 84.8% |
| 35-file corpus with fault injection, no fuzzing | 80.5% | 68.2% |
| After pilot 3 (10 min, fault injection) | **93.4%** | **91.5%** |

Pilot 3 reaches 95.5% of regions and 99.3% of functions. Pilot 3 differs from pilot 2 in the corpus (35 files against 21), the fault injection and the throughput, so the gain cannot be assigned to the injection alone. The error paths are hit, though: the cleanup blocks in `json_value_deep_copy` ran 35, 5 and 2 times, where they ran 0 times before. Each row is a single run.

Reports are in `cov/pilot1/`, `cov/pilot2/` and `cov/pilot3/` (`report.txt`, `html/index.html`). All three are gitignored.

## Gaps
1. **Fixed:** the UTF-8 validator (`verify_utf8_sequence`, `is_valid_utf8`) never saw multibyte input because the harness passed only fixed ASCII strings. With `feed_strings()` it runs on both valid and invalid input. In pilot 2 the invalid-sequence branches ran thousands of times (for example `is_valid_utf8` returned false 5,530 times), with no ASan errors.
2. **Classified, mostly addressed:** I read the source around the 310 lines left uncovered after pilot 2. By cause: allocation failure 132 (43%), NULL-argument guards 57 (18%), valid but unexercised calls 63 (20%), defensive or unreachable code 58 (19%). Fault injection targets the first group. Pilot 3 left 135 lines uncovered.
3. **Still open (about 135 lines):**
   - `json_value_equals` and `json_validate` on unrelated values (about 18 lines)
   - file I/O errors: missing or empty file, write failure on `/dev/full` (about 23 lines)
   - NULL-argument guards (about 20 lines)
   - the number-serializer hook (3 lines)
   - the surrogate-pair branch in `parse_utf16` (6 lines)
   - defensive code (about 30 lines)
4. **Seed defect:** `seeds/strings_escapes.json` holds `Aé世` and `🌍` as literal characters, not the `Aé世` and `🌍` escapes I wrote. I don't know which step decoded them. A test with real escapes reaches the surrogate-pair line. The seed has never exercised escape sequences, and an earlier claim that it did was wrong.
5. **Speed cost:** execs/sec fell from ~16.8k (pilot 1) to ~14.2k (pilot 2) and was ~15.7k in pilot 3, as each input does more work.

## Decisions (`DECISION.md`)
- Docker with a pinned image digest.
- parson is cloned by hand and pinned by `PARSON_VERSION` (documentation only, no submodule).
- 3-byte input header in the harness: flags plus `fail_at` (a harness design, not an AFL++ feature).
- Allocation fault injection with a per-input leak check, installed once at startup.
- Readable `seeds/` with a generated, gitignored `corpus/`.

## Commits
`10fc3c9` DECISION.md · `263e14f` Docker, harness, coverage scripts · `9c0e147` extended harness · `50efcfd` decisions · `44ee42c` seeds/ + generator · `3232a11` docstrings · `f5834d5` `feed_strings()` and the 5 themed seeds · `9df5fd2` earlier version of this report

## Uncommitted
- **Fault injection:** the changes to `harness/fuzz_parse.c` and `tools/make_corpus.sh`. The committed harness is still the one with a single flags byte, so pilot 3 cannot be reproduced from the repository yet.
- `DECISION.md` (updated for the 3-byte header and fault injection)
- `test-edge-cases.json` (user's reference file; not used directly as a seed)
- `.vscode/`

## Caveats
- All figures come from single short runs (30 s to 10 min). They show the pipeline works. They are not the 5-run baseline the proposal requires.
- Zero crashes in 25 minutes of total pilot time says little about parson's safety. Pilot 3 is a modest negative result: no leak or memory error in the allocation-failure paths over 9.4M inputs.
- The classification of the 310 lines comes from reading the source. Only the `is_decimal` and surrogate-pair cases were tested by running an input, and my first guess for `is_decimal` (`-0x1F`) was wrong.
- `verify_utf8_sequence` has 4 uncovered lines in pilot 3 that pilot 2 covered. I assume run-to-run variance and have not confirmed it.
- The Week 1 plan is done. Setup and the harness are ahead of the Week 2 plan, and we have a first pilot report from Week 3.

## Next
1. Fix `seeds/strings_escapes.json` with real escape sequences, and add a deep-nesting seed (more than 2048 levels).
2. Add the open harness items: validate and equals on unrelated values, NULL-argument calls, out-of-range indexes, NaN numbers, file-error cases, the number-serializer hook.
3. Commit the fault-injection harness, `make_corpus.sh` and `DECISION.md`.
4. Longer runs, then the final 5-run campaigns with a fixed time budget.
