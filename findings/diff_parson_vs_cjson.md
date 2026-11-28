# Differential testing: parson vs cJSON

Harness: `harness/diff_parse.c`. Build: `docker/build_diff.sh`. Reference parser:
[cJSON](https://github.com/DaveGamble/cJSON) at the commit in `CJSON_VERSION`.

## What it does

Feeds the same raw bytes (no 3-byte header) to `json_parse_string` (parson) and `cJSON_Parse`,
then classifies:

- **both reject** — agree, nothing to check.
- **both accept, trees differ** — *semantic disagreement*. The harness `abort()`s, so AFL++
  records it as a crash. This is the high-signal case: two parsers that both say "valid"
  disagree on the parsed value.
- **exactly one accepts** — *accept/reject disagreement*. Counted and printed, but **not** a
  crash by default, because JSON parsers legitimately differ at the edges (nesting limits,
  duplicate keys, trailing data, leading zeros). Build with `docker/build_diff.sh strict`
  (`-DDIFF_STRICT_ACCEPT`) to abort on these too, for a separate exploratory run.

Value comparison is tri-state (equal / differ / skip). Numbers compare with a small relative
tolerance; objects whose keys are not unique are *skipped* (equality is ill-defined there)
rather than reported, to avoid false alarms.

How to run:

```sh
git clone https://github.com/DaveGamble/cJSON.git   # pin to CJSON_VERSION
docker/run.sh docker/build_diff.sh
docker/run.sh afl-fuzz -V 3600 -x tools/json.dict -i seeds -o runs/diff1 -- ./build/diff_asan
docker/run.sh ./build/diff_repro seeds/*.json        # replay + accept/reject summary
```

## Observed so far

No semantic disagreement found on the seeds. One **accept/reject** difference, understood:

### parson rejects duplicate-key objects; cJSON accepts them

```
{"a":1,"a":2}     -> parson=reject  cJSON=accept
```

parson's `json_object_add` (parson.c:606-609) looks the key up and returns `JSONFailure`
when it already exists, which fails the whole parse. cJSON keeps every member. RFC 8259
says names within an object **SHOULD** be unique but permits duplicates with unspecified
behaviour, so both are conformant; this is a design choice, not a bug. The oracle correctly
classifies it as accept/reject (not a crash). It is the single accept/reject count seen when
replaying the seed corpus (from `seeds/dotted_keys.json`, which contains `"dup":1,"dup":2`).

## Status

Harness built and validated locally (`build/diff_repro`, macOS clang + ASan): agrees on
normal JSON, classifies deep nesting and duplicate keys without false crashes. A real
fuzzing run (AFL++) has not been done yet; CI runs a short diff smoke-fuzz on every push.
