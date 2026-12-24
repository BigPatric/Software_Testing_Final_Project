#!/usr/bin/env bash
# Build the differential-test binaries (parson vs cJSON). Needs both parson/ and cJSON/
# checked out at their pinned commits (PARSON_VERSION, CJSON_VERSION).
#   build/diff_asan  : AFL++ persistent mode + ASan (fuzzing)
#   build/diff_repro : plain clang + ASan (replay files / triage a crash)
# Define DIFF_STRICT_ACCEPT (pass as $1=strict) to also abort on accept/reject disagreements.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
EXTRA=()
[ "${1:-}" = strict ] && EXTRA=(-DDIFF_STRICT_ACCEPT)
AFL_USE_ASAN=1 afl-clang-fast -g -O1 "${EXTRA[@]}" \
  harness/diff_parse.c parson/parson.c cJSON/cJSON.c -lm -o build/diff_asan
clang -g -O1 -fsanitize=address "${EXTRA[@]}" \
  harness/diff_parse.c parson/parson.c cJSON/cJSON.c -lm -o build/diff_repro
