#!/usr/bin/env bash
# Usage: docker/coverage.sh <queue_dir> [out_dir]  -- replay inputs through fuzz_cov, report line/branch coverage.
set -euo pipefail
cd "$(dirname "$0")/.."
Q=${1:?queue dir}; OUT=${2:-cov}
mkdir -p "$OUT"; rm -f "$OUT"/*.profraw
LLVM_PROFILE_FILE="$OUT/%p.profraw" build/fuzz_cov "$Q"/id:* corpus/* 
llvm-profdata merge -sparse "$OUT"/*.profraw -o "$OUT/cov.profdata"
llvm-cov report build/fuzz_cov -instr-profile="$OUT/cov.profdata" parson/parson.c | tee "$OUT/report.txt"
llvm-cov show build/fuzz_cov -instr-profile="$OUT/cov.profdata" parson/parson.c -format=html -show-branches=count -output-dir="$OUT/html" >/dev/null
