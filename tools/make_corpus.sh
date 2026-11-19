#!/usr/bin/env bash
# Generate corpus/ (AFL++ input) from the readable seeds/*.json.
# Each seed gets one copy per 3-byte header (see DECISION.md): flags, then fail_at low/high byte.
#   flags: 00 = all off, ff = all bits on, 0c = comments + copy mutation
#   fail_at: 0000 = no allocation failure, 0700 = 7th parson allocation fails, 5a00 = 90th
set -euo pipefail
cd "$(dirname "$0")/.."
rm -rf corpus && mkdir corpus
for f in seeds/*.json; do
  b=$(basename "$f" .json)
  for hdr in 000000 ff0000 0c0000 ff0700 ff5a00; do
    { printf "\x${hdr:0:2}\x${hdr:2:2}\x${hdr:4:2}"; cat "$f"; } > "corpus/${b}_h${hdr}.bin"
  done
done
ls corpus | wc -l
