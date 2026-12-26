#!/usr/bin/env bash
# Replay inputs through the LeakSanitizer build to catch heap blocks that are allocated and
# never freed. This is INDEPENDENT of the harness's own g_live leak counter (fuzz_parse.c):
# g_live only accounts for allocations made through parson's hook functions, while LSan sees
# every heap allocation, including any in the harness or in a code path that bypasses the hooks.
#
# LeakSanitizer is Linux-only, so run this inside the container:
#     docker/run.sh tools/replay_leak.sh [DIR ...]
#
# Usage: tools/replay_leak.sh [DIR ...]
#   No args : replay corpus/ only.
#   DIR ... : also replay every file in each DIR (e.g. each run's default/queue).
# Exits non-zero and names the offending input(s) if any input leaks.
set -euo pipefail
cd "$(dirname "$0")/.."

[ -x build/fuzz_lsan ] || { echo "error: build/fuzz_lsan missing. Run: docker/run.sh docker/build.sh" >&2; exit 1; }
# halt_on_error so the first leak stops the batch; detect_leaks is on by default on Linux but set
# it explicitly for clarity. The replay main() frees everything per file, so a report is a real leak.
export ASAN_OPTIONS=detect_leaks=1:halt_on_error=1:abort_on_error=1

files=()
for f in corpus/*; do [ -f "$f" ] && files+=("$f"); done
for d in "$@"; do
  for f in "$d"/*; do [ -f "$f" ] && files+=("$f"); done
done
[ "${#files[@]}" -gt 0 ] || { echo "error: no inputs to replay (empty corpus?)" >&2; exit 1; }

echo "replaying ${#files[@]} inputs through build/fuzz_lsan ..."
if build/fuzz_lsan "${files[@]}"; then
  echo "OK: no leaks on ${#files[@]} inputs"
else
  echo "leak detected -- bisecting to name the offending input(s):" >&2
  rc=0
  for f in "${files[@]}"; do
    if ! build/fuzz_lsan "$f" >/dev/null 2>&1; then
      echo "  offending input: $f" >&2
      rc=1
    fi
  done
  exit "$rc"
fi
