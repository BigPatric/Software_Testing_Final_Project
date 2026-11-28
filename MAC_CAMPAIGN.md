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
