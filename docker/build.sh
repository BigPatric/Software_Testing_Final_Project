#!/usr/bin/env bash
# Builds both binaries inside the container: build/fuzz_asan (AFL++ + ASan) and build/fuzz_cov (llvm-cov).
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
AFL_USE_ASAN=1 afl-clang-fast -g -O1 harness/fuzz_parse.c parson/parson.c -o build/fuzz_asan
clang -g -O0 -fprofile-instr-generate -fcoverage-mapping harness/fuzz_parse.c parson/parson.c -o build/fuzz_cov
# CMPLOG (RedQueen) binary for input-to-state: afl-fuzz -c uses it to learn the bytes behind
# comparisons (keyword matches, the UTF-8 BOM) and splice them in. No sanitizer: it is only
# used for the cmplog analysis pass, not for crash detection.
AFL_LLVM_CMPLOG=1 afl-clang-fast -g -O1 harness/fuzz_parse.c parson/parson.c -o build/fuzz_cmplog
# UBSan replay binary: catches undefined behaviour (integer/shift overflow, bad casts, misaligned
# access) that ASan does not. -fno-sanitize-recover makes any UB abort so a replay surfaces it.
# Uses the same replay main() as fuzz_cov (plain clang, no AFL instrumentation).
clang -g -O1 -fsanitize=undefined -fno-sanitize-recover=undefined \
  harness/fuzz_parse.c parson/parson.c -o build/fuzz_ubsan
