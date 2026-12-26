# Decision: Use Docker for the fuzzing toolchain

## Decision
Run AFL++, ASan and llvm-cov inside the official `aflplusplus/aflplusplus` Docker image instead of installing them on the host.

## Why Docker
- **Matched toolchain:** `afl-clang-fast`, `llvm-cov` and `llvm-profdata` all come from the same LLVM 20. No need to build AFL++ against the host's clang 22, and no coverage profile-format mismatch.
- **Reproducible:** both members use the identical image, which meets the proposal's "same machine, same harness, same build flags" requirement.
- **Fast setup:** no source build of AFL++ or LLVM, and nothing to install on the host.
- **Fair parallel runs:** `--cpuset-cpus` pins each of the 5 runs to its own core.
- **Low overhead:** on Linux, containers add almost no performance cost.

## Container version
| Item | Value |
|---|---|
| Image | `aflplusplus/aflplusplus:stable` |
| Digest (pin this) | `sha256:4616a24e6e6d78ee6610c1b05f8719536925e246df0f3a112e0f405e3b97c825` |
| Base OS | Ubuntu 24.04.5 LTS |
| AFL++ | 5.04a |
| clang / LLVM | 20.1.2 (`/usr/lib/llvm-20/bin`) |
| `llvm-cov`, `llvm-profdata` | In `/usr/lib/llvm-20/bin`, not on `PATH`. Add `ENV PATH=/usr/lib/llvm-20/bin:$PATH`. |

The `stable` tag can move, so always reference the digest.

## Known costs
- Both members need Docker installed.
- Use `--user $(id -u):$(id -g)` to avoid root-owned output files.
- AFL++ may need `AFL_SKIP_CPUFREQ=1` and `AFL_I_DONT_CARE_ABOUT_MISSING_CRASHES=1`, or a host `core_pattern` change.

# Decision: parson is cloned and pinned by `PARSON_VERSION`, not a submodule

`parson/` is gitignored. `PARSON_VERSION` records the commit we use. It is documentation only, and nothing reads it. To reproduce, clone `kgabis/parson` and check out that commit by hand. We chose this over a git submodule to keep the repo simple.

# Decision: header bytes in the harness input

Every fuzz input starts with a 3-byte header, and bytes 3.. are the JSON text. This is a harness design choice, not an AFL++ feature. AFL++ only mutates bytes, so encoding options in the input lets it explore many parson configurations with one binary. Seeds and crash files carry the header, so skip the first 3 bytes when reading a crash by hand.
- **Byte 0, flags:** escape slashes, float format, comments, mutation, file round trip. Bit meanings are in `test_one()` in `harness/fuzz_parse.c`.
- **Bytes 1-2, `fail_at`:** low byte plus the low 4 bits of the next byte (12 bits, 0 to 4095). See the next decision.

(The header was a single flags byte until the fault-injection change.)

# Decision: allocation fault injection and a leak check

The harness installs a wrapper allocator once at startup through `json_set_allocation_functions` and never swaps it, because swapping while parson values are alive would free memory with the wrong function. Per input, `fail_at` makes exactly the Nth parson allocation return NULL (0 means none). After everything is freed, the harness aborts if any parson allocation is still live, so a leak on an error path becomes an AFL++ crash. LeakSanitizer is not used, because it only reports at process exit and a persistent-mode process exits every 10,000 inputs. Reason: about 43% of the lines uncovered before this change were allocation-failure branches that normal inputs cannot reach.

# Decision: readable seeds in `seeds/`, generated `corpus/`

Hand-edit seeds as plain `.json` in `seeds/`. `tools/make_corpus.sh` generates `corpus/` (gitignored) by prefixing each seed with 5 headers: flags `00`, `ff` and `0c` with no failure, plus `ff` with the 7th and the 90th allocation failing. Run it after changing any seed and before fuzzing. AFL++ reads `corpus/`, never `seeds/`.

# Decision: UBSan replay and a JSON dictionary

Two cheap additions that do not change the harness logic:

- **UBSan replay (`build/fuzz_ubsan`, `tools/replay_ubsan.sh`).** A third binary built with `clang -fsanitize=undefined -fno-sanitize-recover=undefined`. It reuses the harness's replay `main()` (not AFL-instrumented) and is run over `corpus/` and each run's `queue`/`crashes` after a campaign. ASan catches memory errors; UBSan catches undefined behaviour it cannot see (integer and shift overflow, bad float-to-int casts, misaligned access), which matters for parson's number parsing. `-fno-sanitize-recover` turns any UB into an abort so a replay fails loudly and names the input. Replaying is deterministic and needs no extra fuzzing time.
- **JSON dictionary (`tools/json.dict`).** An AFL++ `-x` dictionary of JSON tokens (structural characters, `true`/`false`/`null`, escapes including a surrogate pair, numbers, the UTF-8 BOM, comment markers, nesting runs). Byte mutation rarely assembles valid tokens on its own, so the dictionary helps the fuzzer reach deeper parse and serialize states. Used by both `tools/run_campaign.sh` and the CI smoke-fuzz.

# Decision: CI smoke-fuzz on every push/PR

`.github/workflows/ci.yml` runs inside the same digest-pinned AFL++ image. It clones parson at the `PARSON_VERSION` commit, builds all three binaries, regenerates the corpus, smoke-fuzzes for 60 s (failing on any crash), replays corpus and queue through UBSan, and reports line/branch coverage. It is a build-breakage and regression guard, **not** the evaluation campaign (5 x 4 h on dedicated equal cores, run by hand). Inline steps are pinned to `bash`, because the image's default shell is dash and the scripts use `set -o pipefail`.

# Decision: differential testing against cJSON

`harness/diff_parse.c` feeds the same raw bytes (no header) to parson's `json_parse_string` and to cJSON's `cJSON_Parse`, and compares. cJSON was chosen as the reference because, like parson, it is a small single-file C JSON library that drops into the same build. It is cloned and pinned by `CJSON_VERSION`, the same way parson is.

The oracle **aborts only on a semantic disagreement** — both parsers accept but their value trees differ — because that is the high-signal case. Accept/reject disagreements are counted but not treated as crashes by default: JSON parsers legitimately differ at the edges (nesting limits, trailing data, leading zeros, and duplicate keys — parson rejects duplicate keys at `parson.c:606`, cJSON keeps them; RFC 8259 permits both). `docker/build_diff.sh strict` turns accept/reject into aborts for a separate exploratory run. Value comparison is tri-state (equal / differ / skip); objects with non-unique keys are skipped rather than judged, and numbers compare with a small relative tolerance. The diff target fuzzes with `-i seeds` directly, since the raw seed files are valid inputs.

# Decision: CMPLOG (RedQueen) and an at-the-limit nesting seed

- **CMPLOG.** `docker/build.sh` builds a fourth binary, `build/fuzz_cmplog` (`AFL_LLVM_CMPLOG=1`, no sanitizer). `tools/run_campaign.sh` and the CI smoke-fuzz pass it with `afl-fuzz -c` so AFL++ can do input-to-state: learn the concrete bytes behind comparisons (keyword matches like `true`/`null`, the UTF-8 BOM) and splice them in. The benefit for parson is modest because the dictionary already supplies those tokens, but CMPLOG is cheap and standard, and the two help in different ways (the dictionary seeds whole tokens; CMPLOG discovers comparison operands the dictionary does not list).
- **At-the-limit nesting seed.** parson accepts up to 2049 nested empty arrays and rejects 2050 (the check is `nesting > MAX_NESTING` with `MAX_NESTING` = 2048, at the top of `parse_value`, `parson.c:933`; confirmed directly). The old `seeds/deep_nesting.json` sits one past the limit (2050, rejected), so mutation was unlikely to land a valid document exactly at the limit. `seeds/deep_nesting_limit.json` adds the 2049 case, which parses successfully while driving `parse_value` to exactly `MAX_NESTING`, exercising the accept side of the limit check.

# Decision: an independent LeakSanitizer replay, in addition to the in-harness counter

The harness already leak-checks every input through its `g_live` counter (see the allocation-fault-injection decision above), but `g_live` only tracks allocations made through parson's hook functions. To close that gap, `docker/build.sh` builds a fifth binary `build/fuzz_lsan` (plain `clang -fsanitize=address`, the replay `main()`) and `tools/replay_leak.sh` replays the corpus through it with `ASAN_OPTIONS=detect_leaks=1`. LeakSanitizer sees every heap block unfreed at exit regardless of allocator, so it catches leaks in the harness or in any path that bypasses the hooks that `g_live` cannot. It uses the replay `main()` (frees per file, reports at exit) rather than the persistent-mode binary, which cannot leak-check per input. This is a post-campaign confirmation step, like the UBSan replay, not an extra fuzzing cost. Result: clean on all 6249 inputs of the grown corpus (45 base seeds + every queue entry from the five 4 h runs). See `findings/leak_check.md`.

# Decision: run the differential harness as a real campaign, not only on seeds

Up to now the cJSON differential harness (`harness/diff_parse.c`) had only run on the seed files and the 60 s CI smoke-fuzz. To actually search for semantic disagreements it is run as a short multi-run AFL++ campaign of its own (`runs/diff1..3`), seeded from `seeds/` (the diff harness takes raw JSON, no 3-byte header) with the JSON dictionary. The oracle is unchanged: abort only when both parsers accept but their trees differ; count accept/reject differences without aborting. Results and the accept/reject replay summary are recorded in `findings/diff_parson_vs_cjson.md`.
