# Fuzzing parson with AFL++

Software Testing final project, Group 6 (Category 2: Security Testing and Vulnerability Discovery).

We fuzz [parson](https://github.com/kgabis/parson), a small C JSON library that is not covered by OSS-Fuzz, using AFL++ with AddressSanitizer, and measure line and branch coverage with llvm-cov. Each campaign is 5 independent runs with a fixed time budget, reported as median and range ([Klees et al., CCS 2018](https://arxiv.org/abs/1808.09700)).

## Repository layout

| Path | Contents |
|---|---|
| `harness/fuzz_parse.c` | Fuzzing harness that exercises nearly all of parson's public API, with allocation fault injection and a per-input leak check |
| `harness/diff_parse.c` | Differential harness: parson vs cJSON on the same input (see `findings/diff_parson_vs_cjson.md`) |
| `seeds/` | Readable JSON seed files (hand-edited) |
| `docker/` | Pinned AFL++ image and scripts to build (`build.sh`, `build_diff.sh`), run and measure coverage |
| `tools/` | Corpus generator, campaign launcher, results collector, AFL++ JSON dictionary (`json.dict`) and UBSan replay (`replay_ubsan.sh`) |
| `findings/` | Minimal bug reproducers and upstream issue drafts |
| `.github/workflows/ci.yml` | CI: build + short smoke-fuzz + UBSan replay + coverage on every push/PR |
| `PARSON_VERSION` | The parson commit we fuzz |
| `CJSON_VERSION` | The cJSON commit used as the differential reference |
| `DECISION.md` | Design decisions and the reasons for them |
| `PROGRESS_REPORT.md` | Current status, pilot results and coverage numbers |
| `Group6_Proposal.md` | Project proposal |

Generated directories, all gitignored: `parson/`, `cJSON/`, `build/`, `corpus/`, `runs/`, `cov/`.

## Requirements

- Docker. Everything else (AFL++ 5.04a, clang/LLVM 20, llvm-cov) is in the image, pinned by digest in `docker/Dockerfile`.
- A Linux host for real campaigns. `tools/run_campaign.sh` reads `lscpu` and `/sys` to check CPU pinning.
- Python 3 for `tools/collect.sh`. It runs `uv run python` by default; set `PYTHON=python3` to use another interpreter.

## Quick start

```sh
# 1. Get parson at the pinned commit (it is not a submodule)
git clone https://github.com/kgabis/parson.git
git -C parson checkout ec53fb6528b45811df9db0db22cab96a94a96a11

# 2. Build the four binaries: fuzz_asan (AFL++ + ASan), fuzz_cov (llvm-cov),
#    fuzz_cmplog (CMPLOG/RedQueen) and fuzz_ubsan (UBSan replay)
docker/run.sh docker/build.sh

# 3. Generate corpus/ from seeds/
tools/make_corpus.sh

# 4. Short single run to check the setup (60 s), with the dictionary and CMPLOG
docker/run.sh afl-fuzz -V 60 -x tools/json.dict -c ./build/fuzz_cmplog -i corpus -o runs/smoke -- ./build/fuzz_asan

# 5. Coverage of what that run found
docker/run.sh docker/coverage.sh runs/smoke/default/queue cov/smoke
# report: cov/smoke/report.txt, HTML: cov/smoke/html/index.html

# 6. Replay the corpus and that run through UBSan (catches undefined behaviour ASan misses)
docker/run.sh tools/replay_ubsan.sh runs/smoke/default/queue runs/smoke/default/crashes
```

`docker/run.sh` with no arguments opens a shell in the container. The repo is mounted at `/work`, the container runs as your user, and `CPU=<n>` pins it to a CPU (default 0).

## Running a campaign

```sh
tools/run_campaign.sh -d               # dry run: checks and prints the commands only
tools/run_campaign.sh                  # 5 runs x 4 h, CPUs 4-8, output in runs/final1..5
tools/collect.sh -p runs/final -n 5 -c # per-run table plus median/range summary, with coverage
```

`run_campaign.sh` options: `-t` seconds per run (default 14400), `-n` runs (default 5), `-c` first CPU (default 4), `-p` output prefix (default `runs/final`), `-w` wait for the runs to finish. Before starting it refuses to run if:

- the build is older than the harness or `parson.c`, or the corpus is older than the seeds,
- tracked files have uncommitted changes (override with `ALLOW_DIRTY=1`),
- the chosen CPUs are not distinct physical cores with the same max clock (override with `FORCE=1`).

Each run uses the JSON token dictionary `tools/json.dict` (`afl-fuzz -x`) and the CMPLOG binary (`afl-fuzz -c ./build/fuzz_cmplog`). It records the git commit, image ID, binary hash and CPU settings in `runs/final_campaign.txt`. To stop all runs: `kill $(cat runs/final_pids.txt)`.

`collect.sh` writes `runs/final_summary.md` and `runs/final_summary.csv` with line and branch coverage, saved crashes, time to first crash and execs/s for each run.

The default CPUs (4-8) are the E-cores of the i5-1235U we use. On another machine, pick `-c` so the runs land on identical cores. Set the CPU governor or energy preference to performance before a long campaign; the scripts do not change it.

## Input format

Every fuzz input, including the files in `corpus/` and any crash file, starts with a 3-byte header followed by the JSON text:

| Byte | Meaning |
|---|---|
| 0 | Option flags (escape slashes, float format, comments, mutation, file round trip, extra API calls). Bit meanings are in `test_one()` in `harness/fuzz_parse.c`. |
| 1-2 | `fail_at`: 12-bit index; the Nth parson allocation returns NULL (0 = no failure) |
| 3.. | JSON text |

When reading a crash by hand, skip the first 3 bytes. `tools/make_corpus.sh` gives each seed 5 headers: flags `00`, `ff` and `0c` with no failure, and `ff` with the 7th and the 90th allocation failing.

After all values are freed, the harness aborts if any parson allocation is still live, so a leak on an error path shows up as an AFL++ crash.

## Reproducing a crash

```sh
docker/run.sh ./build/fuzz_asan < 'runs/final1/default/crashes/<crash file>'
```

Outside afl-fuzz the ASan build reads one input from stdin and prints a stack trace if it crashes. You can also replay files through the coverage build: `docker/run.sh build/fuzz_cov <file>...`. AFL++ deduplicates crashes by coverage only, so group them by stack trace before counting distinct bugs.

## Differential testing (parson vs cJSON)

`harness/diff_parse.c` feeds the same raw JSON to parson and to [cJSON](https://github.com/DaveGamble/cJSON) and aborts on a *semantic* disagreement (both accept, trees differ). Accept/reject differences are counted, not treated as crashes (parsers differ legitimately at the edges). Details and findings in `findings/diff_parson_vs_cjson.md`.

```sh
git clone https://github.com/DaveGamble/cJSON.git   # pin to CJSON_VERSION
docker/run.sh docker/build_diff.sh                  # build/diff_asan, build/diff_repro
docker/run.sh afl-fuzz -V 3600 -x tools/json.dict -i seeds -o runs/diff1 -- ./build/diff_asan
docker/run.sh ./build/diff_repro seeds/*.json       # replay + accept/reject summary
```

## Status

See `PROGRESS_REPORT.md`. In short: the harness and corpus are final, three pilot runs found no crashes (best pilot: 93.4% line and 91.5% branch coverage of `parson.c`), and the 5-run campaign is next. We found one low-severity bug outside the harness: `json_parse_string_with_comments(NULL)` crashes, while `json_parse_string(NULL)` returns NULL (reproducer and upstream issue draft in `findings/`).
