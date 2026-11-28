#!/usr/bin/env bash
# Builds both binaries inside the container: build/fuzz_asan (AFL++ + ASan) and build/fuzz_cov (llvm-cov).
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
AFL_USE_ASAN=1 afl-clang-fast -g -O1 harness/fuzz_parse.c parson/parson.c -o build/fuzz_asan
clang -g -O0 -fprofile-instr-generate -fcoverage-mapping harness/fuzz_parse.c parson/parson.c -o build/fuzz_cov
# UBSan replay binary: catches undefined behaviour (integer/shift overflow, bad casts, misaligned
# access) that ASan does not. -fno-sanitize-recover makes any UB abort so a replay surfaces it.
# Uses the same replay main() as fuzz_cov (plain clang, no AFL instrumentation).
clang -g -O1 -fsanitize=undefined -fno-sanitize-recover=undefined \
  harness/fuzz_parse.c parson/parson.c -o build/fuzz_ubsan
