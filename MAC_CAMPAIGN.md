# Running a campaign on Apple Silicon (arm64) — complementary, not the baseline

The proposal's evaluation campaign runs on the x86 Linux i5-1235U with per-E-core pinning.
This document is for running an **additional** campaign on an Apple Silicon Mac, as a second
data point. Keep `main` as the x86-Linux baseline; Mac-specific notes live on the
`mac-arm64-campaign` branch.

## What is the same and what differs

- **Native, not emulated.** The pinned `aflplusplus/aflplusplus` base is a multi-arch index,
  so on an arm64 host Docker pulls the arm64 variant and runs native. `docker image inspect
  parson-fuzz --format '{{.Architecture}}'` reports `arm64`.
- **Architecture differs:** arm64 vs x86-64. parson is portable C, so coverage and most bugs
  are architecture-independent, but this is a different compile (different LLVM backend, codegen,
  `strtod`/libc). A crash found here is still a real parson bug; a *performance* number is not
  comparable to the x86 host.
- **No deterministic P/E core pinning.** Inside Docker Desktop's Linux VM, `--cpuset-cpus` binds
  to VM vCPUs, but macOS (QoS) decides which physical performance/efficiency core backs each
  vCPU and may migrate threads. The proposal's "5 equal cores" fairness therefore holds only
  approximately. Report the Mac runs as complementary and say so.
- **Docker Desktop overhead.** The Linux VM and virtiofs file mounts add syscall/fork-server
  overhead, so execs/s is lower and noisier than bare metal. With the current heavy harness
  (ASan + CMPLOG, many operations per input) expect a few hundred to low-thousands execs/s.

## Prerequisites

- Docker Desktop running. This Mac's VM exposes 10 vCPUs (`docker run --rm parson-fuzz nproc`),
  enough for 5 parallel runs.
- parson and cJSON checked out at their pinned commits (see `PARSON_VERSION`, `CJSON_VERSION`).
- `FORCE=1` is required: `tools/run_campaign.sh`'s CPU-equality check uses `lscpu` / `/sys`,
  which do not exist on macOS, so it cannot verify the cores and refuses without the override.

## Commands

```sh
# 1. parson (and cJSON, only if you also run the differential harness)
git clone https://github.com/kgabis/parson.git
git -C parson checkout "$(grep -oE '[0-9a-f]{40}' PARSON_VERSION)"

# 2. Build the four binaries inside the container
docker/run.sh docker/build.sh

# 3. Corpus
tools/make_corpus.sh

# 4. Campaign: 5 runs, each pinned to a distinct vCPU (0..4). FORCE=1 skips the Linux CPU check.
#    -w waits for all runs; drop it to return immediately (then: kill $(cat runs/mac_pids.txt)).
FORCE=1 tools/run_campaign.sh -n 5 -c 0 -t 14400 -p runs/mac -w

# 5. Collect the per-run table + median/range summary + coverage
tools/collect.sh -p runs/mac -n 5 -c
```

Shorten `-t` (e.g. `-t 3600` for 1 h) for a quicker complementary run; coverage saturates in
seconds, so the extra time mostly serves crash discovery.

## Pipeline validation already done here

A 2-run × 120 s smoke on this Mac (`runs/smoke`) completed cleanly: ~80k and ~91k execs,
0 crashes, 0 hangs, 94.2–94.6% line and 91.3–91.7% branch coverage of `parson.c`, and
`collect.sh` produced the summary table. This confirms the `run_campaign.sh → collect.sh`
pipeline works end to end on arm64; it is not a baseline result.

## Complementary campaign result (arm64, 5 × 4 h)

Ran on an Apple Silicon **M4** under `caffeinate -dimsu`, native arm64, 5 independent runs
(seeds 1..5) on vCPUs 0..4, 14400 s each, with the dictionary and CMPLOG, writing to
`runs/mac1..5`. Metadata in `runs/mac_campaign.txt`; summary in `runs/mac_summary.md` /
`runs/mac_summary.csv`. **This is a complementary data point, not the x86 i5-1235U baseline**
(see the caveats above: different arch/codegen, no deterministic P/E pinning, VM overhead).

| Run | Execs   | Execs/s | Queue | Cycles | Stability | Crashes | Hangs | Line % | Branch % |
|-----|---------|---------|-------|--------|-----------|---------|-------|--------|----------|
| 1   | 57.9 M  | 4024    | 1241  | 67     | 99.66%    | 0       | 0     | 97.00  | 94.55    |
| 2   | 67.8 M  | 4711    | 1167  | 68     | 99.66%    | 0       | 0     | 97.00  | 94.80    |
| 3   | 53.6 M  | 3725    | 1239  | 78     | 99.66%    | 0       | 0     | 96.90  | 94.80    |
| 4   | 57.6 M  | 4002    | 1309  | 61     | 99.66%    | 0       | 0     | 96.90  | 94.80    |
| 5   | 44.3 M  | 3074    | 1248  | 54     | 99.66%    | 0       | 0     | 96.90  | 94.80    |

**Median / range over the 5 runs:**

| Metric            | Median | Range            |
|-------------------|--------|------------------|
| Line coverage %   | 96.90  | 96.90 – 97.00    |
| Branch coverage % | 94.80  | 94.55 – 94.80    |
| Saved crashes     | 0      | 0 – 0            |
| Execs/s           | 4002   | 3074 – 4711      |

Observations:

- **0 crashes, 0 hangs** across all 5 runs and ~281 M total executions. With UBSan replay,
  differential testing vs cJSON, and CMPLOG all clean too, parson is robust under this harness.
  The one known NULL-deref is on an invalid-API path (`json_parse_string_with_comments(NULL)`),
  not reachable by the fuzzer from normal input.
- **Coverage is tight across runs** (line 96.90–97.00%, branch 94.55–94.80%): the corpus has
  saturated and run-to-run variance is small, which is the stability Klees et al. look for.
- **execs/s is lower and noisier than bare metal** (3074–4711) — Docker Desktop VM + virtiofs
  overhead, plus macOS QoS scheduling P/E cores non-deterministically. Performance numbers are
  therefore **not** comparable to the x86 host; only crash/coverage findings carry over.
- Stability 99.66% (persistent-mode harness, almost no unstable edges).
