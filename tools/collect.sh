#!/usr/bin/env bash
# Collect the evaluation metrics from finished AFL++ runs into one table.
#
# Usage: tools/collect.sh [-p PREFIX] [-n RUNS] [-c] [-f]
#   -p  run directory prefix; run i is PREFIX<i> (default runs/final)
#   -n  number of runs (default 5)
#   -c  also measure line/branch coverage (replays each run's queue through the llvm-cov build)
#   -f  redo coverage even if cov/<name><i>/report.txt already exists
# Prints per-run rows and a median / range summary (as in Klees et al., CCS 2018), and writes
# PREFIX_summary.md and PREFIX_summary.csv.
#
# Per run:  line%, branch% (llvm-cov)  |  unique crashes (AFL++ saved_crashes, deduplicated by
# coverage only, so triage them by stack trace)  |  time to first crash (from the crash file name)
set -euo pipefail
cd "$(dirname "$0")/.."

P=runs/final; N=5; COV=0; FORCE=0
while getopts "p:n:cf" o; do
  case $o in p) P=$OPTARG;; n) N=$OPTARG;; c) COV=1;; f) FORCE=1;; *) exit 2;; esac
done

PY=${PYTHON:-"uv run python"}
$PY - "$P" "$N" "$COV" "$FORCE" <<'PYEOF'
import csv, glob, os, re, statistics as st, subprocess, sys

prefix, n, want_cov, force = sys.argv[1], int(sys.argv[2]), sys.argv[3] == "1", sys.argv[4] == "1"
name = os.path.basename(prefix)

def read_stats(path):
    out = {}
    for line in open(path):
        if ":" in line:
            k, v = line.split(":", 1)
            out[k.strip()] = v.strip()
    return out

def coverage(i, qdir):
    cdir = f"cov/{name}{i}"
    rep = f"{cdir}/report.txt"
    if want_cov and (force or not os.path.exists(rep)):
        print(f"run {i}: measuring coverage ...", file=sys.stderr)
        subprocess.run(["docker/run.sh", "docker/coverage.sh", qdir, cdir],
                       stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, check=True)
    if not os.path.exists(rep):
        return None, None
    for line in open(rep):
        if line.startswith("TOTAL"):
            f = line.split()
            return float(f[9].rstrip("%")), float(f[12].rstrip("%"))   # Lines Cover, Branches Cover
    return None, None

rows = []
for i in range(1, n + 1):
    d = f"{prefix}{i}/default"
    if not os.path.exists(f"{d}/fuzzer_stats"):
        sys.exit(f"error: {d}/fuzzer_stats not found (run {i} missing or not started)")
    s = read_stats(f"{d}/fuzzer_stats")
    times = []
    for f in glob.glob(f"{d}/crashes/id:*"):
        m = re.search(r"time:(\d+)", os.path.basename(f))
        if m:
            times.append(int(m.group(1)) / 1000.0)
    lines, branches = coverage(i, f"{d}/queue")
    rows.append({
        "run": i, "run_time_s": int(s["run_time"]), "execs": int(s["execs_done"]),
        "execs_per_sec": float(s["execs_per_sec"]), "cycles": int(s["cycles_done"]),
        "queue": int(s["corpus_count"]), "stability": s.get("stability", "?"),
        "crashes": int(s["saved_crashes"]), "hangs": int(s["saved_hangs"]),
        "first_crash_s": min(times) if times else None,
        "line_pct": lines, "branch_pct": branches,
    })

def fmt(v, p=1):
    return "-" if v is None else (f"{v:.{p}f}" if isinstance(v, float) else str(v))

out = []
out.append(f"## Runs ({prefix}1..{n})\n")
out.append("| Run | Time (s) | Execs | Execs/s | Queue | Cycles | Stability | Crashes | Hangs | First crash (s) | Lines % | Branches % |")
out.append("|---|---|---|---|---|---|---|---|---|---|---|---|")
for r in rows:
    out.append(f"| {r['run']} | {r['run_time_s']} | {r['execs']} | {fmt(r['execs_per_sec'], 0)} | {r['queue']} | "
               f"{r['cycles']} | {r['stability']} | {r['crashes']} | {r['hangs']} | {fmt(r['first_crash_s'])} | "
               f"{fmt(r['line_pct'], 2)} | {fmt(r['branch_pct'], 2)} |")

def summ(label, key, p=2):
    vals = [r[key] for r in rows if r[key] is not None]
    if not vals:
        return f"| {label} | - | - |"
    return f"| {label} | {fmt(float(st.median(vals)), p)} | {fmt(float(min(vals)), p)} to {fmt(float(max(vals)), p)} |"

out.append("\n## Summary (median and range over runs)\n")
out.append("| Metric | Median | Range |")
out.append("|---|---|---|")
out.append(summ("Line coverage %", "line_pct"))
out.append(summ("Branch coverage %", "branch_pct"))
out.append(summ("Saved crashes", "crashes", 0))
crashed = [r for r in rows if r["first_crash_s"] is not None]
out.append(summ("Time to first crash (s), runs that crashed", "first_crash_s", 1))
out.append(summ("Execs per second", "execs_per_sec", 0))
out.append(f"\nRuns with at least one crash: {len(crashed)} of {n}.")

times = [r["run_time_s"] for r in rows]
if max(times) > 1.01 * min(times):
    out.append(f"\nWARNING: run times differ ({min(times)} to {max(times)} s). The time budget is not equal "
               "across runs, so the comparison is not fair. Check for unfinished or interrupted runs.")
if want_cov is False and all(r["line_pct"] is None for r in rows):
    out.append("\nCoverage was not measured. Re-run with -c.")

text = "\n".join(out) + "\n"
print(text)
open(f"{prefix}_summary.md", "w").write(text)
with open(f"{prefix}_summary.csv", "w", newline="") as f:
    w = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
    w.writeheader(); w.writerows(rows)
print(f"wrote {prefix}_summary.md and {prefix}_summary.csv", file=sys.stderr)
PYEOF
