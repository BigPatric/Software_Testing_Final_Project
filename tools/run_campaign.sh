#!/usr/bin/env bash
# Launch N independent AFL++ runs in parallel, each on its own physical core, with the same
# fixed time budget, the same binary and the same corpus. Only the RNG seed differs (1..N).
#
# Usage: tools/run_campaign.sh [-t SECONDS] [-n RUNS] [-c FIRST_CPU] [-p PREFIX] [-d] [-w]
#   -t  time budget per run in seconds (default 14400 = 4 hours)
#   -n  number of runs (default 5)
#   -c  first logical CPU; run i uses CPU c+i-1 (default 4 = first E-core on the i5-1235U)
#   -p  output prefix; run i writes to PREFIX<i> (default runs/final)
#   -d  dry run: do every check and print the commands, start nothing
#   -w  wait until all runs finish (otherwise this script returns right after launching)
# Environment: ALLOW_DIRTY=1 skips the clean-git check, FORCE=1 skips the core check.
set -euo pipefail
cd "$(dirname "$0")/.."

T=14400; N=5; C=4; P=runs/final; DRY=0; WAIT=0
while getopts "t:n:c:p:dw" o; do
  case $o in
    t) T=$OPTARG;; n) N=$OPTARG;; c) C=$OPTARG;; p) P=$OPTARG;; d) DRY=1;; w) WAIT=1;;
    *) exit 2;;
  esac
done
die() { echo "error: $*" >&2; exit 1; }

# ---- checks: everything that would make the runs unequal or unreproducible ----------------
[ -x build/fuzz_asan ] || die "build/fuzz_asan is missing. Run: docker/run.sh docker/build.sh"
[ -x build/fuzz_cmplog ] || die "build/fuzz_cmplog is missing. Run: docker/run.sh docker/build.sh"
[ -n "$(ls -A corpus 2>/dev/null)" ] || die "corpus/ is empty. Run: tools/make_corpus.sh"
[ -f tools/json.dict ] || die "tools/json.dict is missing."
[ ! harness/fuzz_parse.c -nt build/fuzz_asan ] || die "harness is newer than build/fuzz_asan. Rebuild it."
[ ! parson/parson.c -nt build/fuzz_asan ] || die "parson.c is newer than build/fuzz_asan. Rebuild it."
[ -z "$(find seeds tools/make_corpus.sh -newer corpus -print -quit)" ] \
  || die "seeds or make_corpus.sh are newer than corpus/. Run: tools/make_corpus.sh"
for i in $(seq 1 "$N"); do
  [ ! -e "$P$i" ] || die "$P$i already exists. Move it away or choose another -p."
done
if [ -n "$(git status --porcelain --untracked-files=no)" ] && [ "${ALLOW_DIRTY:-0}" != 1 ]; then
  die "tracked files have uncommitted changes. Commit them first (or set ALLOW_DIRTY=1)."
fi

# Chosen CPUs must be distinct physical cores with the same max clock (no P/E mixing, no SMT pairs).
CPUS=$(seq "$C" $((C + N - 1)) | tr '\n' ' ')
if ! lscpu -p=CPU,CORE,MAXMHZ | grep -v '^#' | awk -F, -v list="$CPUS" '
    BEGIN { n = split(list, a, " "); for (i = 1; i <= n; i++) want[a[i]] = 1 }
    ($1 in want) {
      seen++
      if (core[$2]++) { print "  cpu " $1 " shares physical core " $2 " with another chosen cpu"; bad = 1 }
      if (mhz == "") mhz = $3
      else if ($3 != mhz) { print "  mixed max clocks: " mhz " and " $3 " MHz (P-cores mixed with E-cores?)"; bad = 1 }
    }
    END { if (seen != n) { print "  only " seen " of " n " requested cpus exist"; bad = 1 } exit bad }'; then
  [ "${FORCE:-0}" = 1 ] || die "CPUs $CPUS are not equal cores (see above). Pick another -c, or FORCE=1."
fi

# ---- record what this campaign ran with -----------------------------------------------------
mkdir -p "$(dirname "$P")"
META="${P}_campaign.txt"
if [ "$DRY" = 0 ]; then
  {
    echo "started:      $(date -Iseconds)"
    echo "command:      $0 $*"
    echo "budget:       $T s per run, $N runs, cpus: $CPUS"
    echo "git commit:   $(git rev-parse HEAD)"
    echo "parson:       $(cat PARSON_VERSION 2>/dev/null)"
    echo "base image:   $(grep -m1 '^FROM' docker/Dockerfile)"
    echo "image id:     $(docker image inspect parson-fuzz --format '{{.Id}}' 2>/dev/null || echo unknown)"
    echo "binary:       $(sha256sum build/fuzz_asan | cut -d' ' -f1)"
    echo "corpus files: $(ls corpus | wc -l)"
    echo "cpu:          $(lscpu | sed -n 's/^Model name: *//p')"
    echo "governor/epp: $(cat /sys/devices/system/cpu/cpu"$C"/cpufreq/scaling_governor 2>/dev/null)/$(cat /sys/devices/system/cpu/cpu"$C"/cpufreq/energy_performance_preference 2>/dev/null)"
    echo "kernel:       $(uname -sr)"
  } > "$META"
  : > "${P}_pids.txt"
fi

# ---- launch ---------------------------------------------------------------------------------
for i in $(seq 1 "$N"); do
  cpu=$((C + i - 1))
  cmd=(docker/run.sh afl-fuzz -V "$T" -s "$i" -x tools/json.dict -c ./build/fuzz_cmplog -i corpus -o "$P$i" -- ./build/fuzz_asan)
  echo "run $i: CPU=$cpu ${cmd[*]}"
  if [ "$DRY" = 0 ]; then
    # < /dev/null keeps run.sh from adding -it when launched from an interactive shell
    CPU=$cpu nohup "${cmd[@]}" < /dev/null > "$P$i.log" 2>&1 &
    echo $! >> "${P}_pids.txt"
  fi
done

if [ "$DRY" = 1 ]; then echo "dry run: nothing started"; exit 0; fi
echo "started $N runs for $T s. Metadata: $META"
echo "watch:  grep -E 'run_time|execs_done|saved_crashes|corpus_count' ${P}*/default/fuzzer_stats"
echo "stop:   kill \$(cat ${P}_pids.txt)"
echo "after:  tools/collect.sh -p $P -n $N -c"
if [ "$WAIT" = 1 ]; then wait; echo "all runs finished"; fi
