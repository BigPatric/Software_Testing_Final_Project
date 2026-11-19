#!/usr/bin/env bash
# Generate corpus/ (AFL++ input) from the readable seeds/*.json.
# Each seed gets one copy per flags byte (see DECISION.md): 00 = all off, 7f = bits 0-6 on, 0c = comments + copy mutation.
set -euo pipefail
cd "$(dirname "$0")/.."
rm -rf corpus && mkdir corpus
for f in seeds/*.json; do
  b=$(basename "$f" .json)
  for fl in 00 7f 0c; do
    { printf "\x$fl"; cat "$f"; } > "corpus/${b}_f${fl}.bin"
  done
done
ls corpus | wc -l
