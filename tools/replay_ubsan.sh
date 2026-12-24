#!/usr/bin/env bash
# Replay inputs through the UBSan build to surface undefined behaviour (integer/shift
# overflow, bad float->int casts, misaligned access) that ASan cannot see.
#
# Usage: tools/replay_ubsan.sh [DIR ...]
#   No args : replay corpus/ only.
#   DIR ... : also replay every file in each DIR (e.g. a run's default/queue and
#             default/crashes). Non-file entries (.state/) are skipped.
# Exits non-zero and names the offending input if any input triggers UB.
set -euo pipefail
cd "$(dirname "$0")/.."

[ -x build/fuzz_ubsan ] || { echo "error: build/fuzz_ubsan missing. Run: docker/run.sh docker/build.sh" >&2; exit 1; }
export UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1:abort_on_error=1

files=()
for f in corpus/*; do [ -f "$f" ] && files+=("$f"); done
for d in "$@"; do
  for f in "$d"/*; do [ -f "$f" ] && files+=("$f"); done
done
[ "${#files[@]}" -gt 0 ] || { echo "error: no inputs to replay (empty corpus?)" >&2; exit 1; }

echo "replaying ${#files[@]} inputs through build/fuzz_ubsan ..."
if build/fuzz_ubsan "${files[@]}"; then
  echo "OK: no undefined behaviour on ${#files[@]} inputs"
else
  echo "UB detected -- bisecting to name the offending input(s):" >&2
  rc=0
  for f in "${files[@]}"; do
    if ! build/fuzz_ubsan "$f" >/dev/null 2>&1; then
      echo "  offending input: $f" >&2
      rc=1
    fi
  done
  exit "$rc"
fi
