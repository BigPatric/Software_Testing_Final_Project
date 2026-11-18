#!/usr/bin/env bash
# Builds both binaries inside the container: build/fuzz_asan (AFL++ + ASan) and build/fuzz_cov (llvm-cov).
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
AFL_USE_ASAN=1 afl-clang-fast -g -O1 harness/fuzz_parse.c parson/parson.c -o build/fuzz_asan
clang -g -O0 -fprofile-instr-generate -fcoverage-mapping harness/fuzz_parse.c parson/parson.c -o build/fuzz_cov
