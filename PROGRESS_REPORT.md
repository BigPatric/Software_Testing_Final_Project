# Progress Report (Week 1)

Target: **parson** (C JSON library), commit `ec53fb6`. Method: AFL++ + ASan, coverage via llvm-cov.

## Done
| Area | Result |
|---|---|
| Toolchain | Docker image `aflplusplus/aflplusplus` pinned by digest (Ubuntu 24.04, AFL++ 5.04a, LLVM 20.1.2). `llvm-cov` and `llvm-profdata` match the compiler. Reasons in `DECISION.md`. |
| Scripts | `docker/Dockerfile`, `run.sh` (container launcher, CPU pinning, non-root user), `build.sh` (builds `fuzz_asan` and `fuzz_cov`), `coverage.sh` (replay a queue, report, HTML). `tools/run_campaign.sh` launches N parallel AFL++ runs (default 5 runs of 4 hours, each on its own E-core, fixed seed per run) and refuses stale builds, uncommitted tracked changes and mixed P/E or SMT-sharing cores. `tools/collect.sh` builds the per-run table and the median and range summary (coverage, crashes, time to first crash, execs/s). |
| Harness | `harness/fuzz_parse.c` covers nearly all of parson's public API (98.6% of functions). A 3-byte header selects options (flags byte, then a 12-bit `fail_at`). `feed_strings()` passes fuzz-derived strings (raw input, tree keys and values) to `init_string*`, `set_string*`, `dotset_string*`, `append_string*` and `replace_string*`, which reaches the UTF-8 validator. A wrapper allocator fails the Nth parson allocation, and a per-input check aborts on any leaked parson allocation. Flag bit 7 adds comparison and validation against unrelated values, out-of-range indexes, NaN and infinity numbers, NULL-argument calls, file-error cases and a custom number serializer. The same source builds with `afl-clang-fast` (persistent mode) or plain clang (replay). |
| Sanitizers & dict | Added a UBSan replay binary (`build/fuzz_ubsan`) and `tools/replay_ubsan.sh`, which replay `corpus/` and each run's queue/crashes to catch undefined behaviour ASan misses (integer/shift overflow, bad casts). Added an AFL++ JSON token dictionary (`tools/json.dict`), now used by the campaign (`afl-fuzz -x`) and CI. Local UBSan replay of the 40-file corpus is clean (no UB). |
| Differential | `harness/diff_parse.c` compares parson against cJSON (pinned by `CJSON_VERSION`) on the same input; `docker/build_diff.sh` builds it. Aborts only on a semantic disagreement (both accept, trees differ); accept/reject differences are counted, not crashed. Validated locally; a real AFL++ campaign has now been run (3 x 1 h, `runs/diff1..3`, arm64): **0 semantic disagreements** over ~107 M executions. Of the 135 accept/reject differences over the accumulated corpus, **10 expose a real parson bug**: a lone `-` at the top level parses as the number 0 (`is_decimal` accepts a zero-length span; known upstream as open PR kgabis/parson#232; reproducer `findings/bare_minus_parses_as_zero.c`). The other 125 split as follows. parson is lenient on trailing commas (14). cJSON is lenient on duplicate keys (35), malformed `\u` escapes (17), leading zeros (14), raw control characters (13), control bytes as whitespace (13) and exponent overflow (12). The nesting limits differ (7). Documented in `findings/diff_parson_vs_cjson.md`. |
| CI | `.github/workflows/ci.yml` runs on push/PR inside the same pinned AFL++ image, as two jobs. `build-and-smoke`: clones parson, builds all three binaries, regenerates the corpus, smoke-fuzzes 60 s (with the dictionary) failing on any crash, replays corpus and queue through UBSan, reports line/branch coverage. `diff-smoke`: clones parson and cJSON, builds the diff binaries, runs a 60 s differential fuzz on the seeds and fails on any disagreement crash. Not the evaluation campaign; a build-breakage and regression guard. |
| Seeds | Readable JSON in `seeds/` (9 files: 6 themed, namely strings/escapes, numbers, nesting, dotted keys, comments and a 2050-level deep nesting seed, a 2049-level at-the-limit nesting seed, plus the 2 original ones). `tools/make_corpus.sh` generates `corpus/` (45 files: 5 headers per seed, flags `00`, `ff` and `0c` with no failure, plus `ff` with the 7th and the 90th allocation failing). `strings_escapes.json` now holds real escape sequences. |
| CMPLOG | `docker/build.sh` also builds `build/fuzz_cmplog` (`AFL_LLVM_CMPLOG=1`). The campaign and CI smoke-fuzz pass it with `afl-fuzz -c` for input-to-state (RedQueen), which learns the bytes behind comparisons (keywords, the UTF-8 BOM). Benefit here is modest since the dictionary already supplies those tokens, but it is standard practice and cheap. |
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
| Latest harness and fixed seed, no fuzzing | 85.9% | 72.8% |

The last row is seeds only (functions reach 100%), measured after the bit 7 additions. No pilot has been run on the latest harness yet, so it is not comparable to the pilot rows.

Pilot 3 reaches 95.5% of regions and 99.3% of functions. Pilot 3 differs from pilot 2 in the corpus (35 files against 21), the fault injection and the throughput, so the gain cannot be assigned to the injection alone. The error paths are hit, though: the cleanup blocks in `json_value_deep_copy` ran 35, 5 and 2 times, where they ran 0 times before. Each row is a single run.

Reports are in `cov/pilot1/`, `cov/pilot2/` and `cov/pilot3/` (`report.txt`, `html/index.html`). All three are gitignored.

## Gaps
1. **Fixed:** the UTF-8 validator (`verify_utf8_sequence`, `is_valid_utf8`) never saw multibyte input because the harness passed only fixed ASCII strings. With `feed_strings()` it runs on both valid and invalid input. In pilot 2 the invalid-sequence branches ran thousands of times (for example `is_valid_utf8` returned false 5,530 times), with no ASan errors.
2. **Classified, mostly addressed:** I read the source around the 310 lines left uncovered after pilot 2. By cause: allocation failure 132 (43%), NULL-argument guards 57 (18%), valid but unexercised calls 63 (20%), defensive or unreachable code 58 (19%). Fault injection targets the first group. Pilot 3 left 135 lines uncovered.
3. **Addressed in the harness, not yet measured by a pilot:** the 135 lines left after pilot 3 were mostly comparison and validation on unrelated values, file I/O errors, NULL-argument guards, the number-serializer hook and the surrogate-pair branch. All have inputs or calls now (commit `0536f02`). About 30 lines of defensive code are not expected to be reachable.
4. **Fixed:** `seeds/strings_escapes.json` held literal characters instead of the escape sequences I wrote, so it never exercised escape handling, and an earlier claim that it did was wrong. The cause appears to be that escape sequences typed into my tool-call text are decoded before they reach the file (the same thing happened to this report). The seed was rewritten with the backslashes built in code and checked.
5. **Found and minimized: NULL-pointer crash in parson.** `json_parse_string_with_comments(NULL)` dereferences NULL in `strlen` (via `parson_strdup`, `parson.c:286`, called from `parson.c:1404`), while `json_parse_string(NULL)` guards NULL and returns NULL. It needs a caller passing NULL, so severity is low. It is left out of the harness. A minimal ASan reproducer is in `findings/null_deref_parse_with_comments.c` and a draft upstream issue (with a one-line fix) is in `findings/UPSTREAM_ISSUE.md`. The bug is still present on parson's current master (same commit as the pinned one). Not yet filed with the maintainers.
6. **Fixed, both sides of the limit:** `seeds/deep_nesting.json` nests 2050 arrays (rejected) and `seeds/deep_nesting_limit.json` nests 2049 (the deepest parson accepts, driving `parse_value` to exactly `MAX_NESTING` = 2048). Boundary confirmed directly: 2049 accepted, 2050 rejected. The at-limit seed exercises the accept side of the limit check, which mutation from the 2050 seed was unlikely to reach. An ASan replay of the at-limit seed with all flags on (recursive deep-copy, serialize and compare at depth 2049) is clean -- no stack overflow or memory error.
7. **Still open:** `fail_at` is capped at 4095, so on large inputs later allocations cannot be made to fail.
7. **Speed cost:** execs/sec fell from ~16.8k (pilot 1) to ~14.2k (pilot 2) and was ~15.7k in pilot 3, as each input does more work.

## Decisions (`DECISION.md`)
- Docker with a pinned image digest.
- parson is cloned by hand and pinned by `PARSON_VERSION` (documentation only, no submodule).
- 3-byte input header in the harness: flags plus `fail_at` (a harness design, not an AFL++ feature).
- Allocation fault injection with a per-input leak check, installed once at startup.
- Readable `seeds/` with a generated, gitignored `corpus/`.

## Commits
`10fc3c9` DECISION.md · `263e14f` Docker, harness, coverage scripts · `9c0e147` extended harness · `50efcfd` decisions · `44ee42c` seeds/ + generator · `3232a11` docstrings · `f5834d5` `feed_strings()` and the 5 themed seeds · `9df5fd2` earlier version of this report · `738e2e1` report with pilot 3 · `1317457` fault injection and leak check · `5b5f698` DECISION.md for the 3-byte header · `0536f02` bit 7 harness additions and seed fix · `b5dfb74` .gitignore · `861936f` report update · `ff2c6be` deep nesting seed · `0820723` report update · `c0d9469` campaign and collect scripts

## Uncommitted
- `test-edge-cases.json` (user's reference file; not used directly as a seed)

Pilot 3 ran before the bit 7 additions and before the corpus switched its all-on flags byte from `7f` to `ff`, so it cannot be reproduced exactly from the current repository.

## Caveats
- All figures come from single short runs (30 s to 10 min). They show the pipeline works. They are not the 5-run baseline the proposal requires.
- Zero crashes in 25 minutes of total pilot time says little about parson's safety. Pilot 3 is a modest negative result: no leak or memory error in the allocation-failure paths over 9.4M inputs.
- The classification of the 310 lines comes from reading the source. Only the `is_decimal` and surrogate-pair cases were tested by running an input, and my first guess for `is_decimal` (`-0x1F`) was wrong.
- `verify_utf8_sequence` has 4 uncovered lines in pilot 3 that pilot 2 covered. I assume run-to-run variance and have not confirmed it.
- No fuzzing run has used the latest harness (bit 7 additions) or the deep nesting seed. Their effect was checked only by replaying the seeds, so the best measured fuzzing result is still pilot 3 on the earlier harness.
- The machine is an i5-1235U hybrid CPU: logical CPUs 0-3 are P-cores (two hyperthreaded cores), 4-11 are eight E-cores. All pilots ran on CPU 2, a P-core thread. The campaign uses E-cores 4-8, which are identical and one thread per core, so the runs are equal, but throughput will be much lower than in the pilots (a 10-second test on E-cores gave about 2.5-2.8k execs/s including startup, against 15-16k in the pilots). The pilot numbers cannot be compared with the campaign.
- The cores are on the `powersave` governor with energy preference `power`. The scripts do not change this, so it has to be set before the campaign (and restored afterwards). The laptop is a 15 W part, so sustained load may throttle, equally across the parallel runs.
- The two scripts were tested with dry runs, a 10-second two-run launch and a 10-second collect with coverage. Crash-time parsing was tested with made-up crash files. The dirty-tree and stale-build refusals, the stop command and runs longer than 10 seconds were not tested.
- Run length: in pilot 3 the run had 99.5% of its final edges after 2 minutes and 99.9% after 7.5 minutes, so coverage is expected to saturate early and the long runs mainly serve crash discovery. This is evidence for the earlier harness only. In a 10-second test the latest harness and corpus already reached about 94% lines and 91% branches, so the 5 runs will probably differ little in coverage.
- The Week 1 plan is done. Setup and the harness are ahead of the Week 2 plan, and we have a first pilot report from Week 3.

## Next
1. Treat the harness and corpus as final for now (decision: they are good enough), and do not run another pilot.
2. File the `json_parse_string_with_comments(NULL)` crash upstream using the draft in `findings/UPSTREAM_ISSUE.md` (reproducer and one-line fix included).
3. Before the campaign: set the energy preference of CPUs 4-8 to `performance`, keep the laptop on AC power and awake, and make sure tracked files are committed.
4. Run `tools/run_campaign.sh` (5 runs, 4 hours each, CPUs 4-8; 2 hours if time is short), then `tools/collect.sh -c` for the table.
5. Triage any crashes with an ASan build (skip the 3-byte header when reading a crash file), deduplicate by stack trace, and report confirmed bugs upstream.
