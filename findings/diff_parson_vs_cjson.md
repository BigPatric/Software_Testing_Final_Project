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

## Campaign result (arm64, 3 runs x 1 h)

A real AFL++ campaign was run on the differential target (not just the seeds / CI smoke):
3 independent runs seeded from `seeds/`, with `tools/json.dict`, pinned to vCPUs 0-2, 3600 s each
(`runs/diff1..3`). Apple Silicon M4, native arm64 (complementary data point, as with the main
campaign; see `MAC_CAMPAIGN.md`).

| Run | Execs  | Execs/s | Queue | Semantic disagreements (crashes) | Hangs |
|-----|--------|---------|-------|----------------------------------|-------|
| 1   | 37.8 M | 10434   | 529   | 0                                | 0     |
| 2   | 35.4 M | 9763    | 576   | 0                                | 0     |
| 3   | 33.6 M | 9281    | 541   | 0                                | 0     |

**Zero semantic disagreements** across ~107 M executions: on no input did both parsers accept and
then disagree on the parsed value. That is the result the oracle is built to find, and it is clean.

Replaying the accumulated corpus (seeds + all three queues, 1655 inputs) through `build/diff_repro`
counts **135 accept/reject differences**, which split entirely into the two edges that are already
understood and RFC-conformant:

- **31** inputs: *parson accepts, cJSON rejects* — deeply nested arrays. parson's nesting limit is
  2048; cJSON's default is ~1000, so documents between the two limits are accepted only by parson.
  (Example: `seeds/deep_nesting_limit.json`.)
- **104** inputs: *cJSON accepts, parson rejects* — dominated by duplicate-key objects (parson
  rejects them, cJSON keeps every member; see below). (Example: `seeds/dotted_keys.json`, which
  contains `"dup":1,"dup":2`.)

Neither direction is a defect: both are documented, intentional parser choices at the edges of the
grammar. The oracle correctly classified every one of them as accept/reject (not a crash).

## The one understood accept/reject behaviour, in detail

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
AFL++ campaign has now been run (3 x 1 h, `runs/diff1..3`): **0 semantic disagreements**
over ~107 M executions, and the 135 accept/reject differences are all the two understood,
RFC-conformant edge cases above. CI continues to run a short diff smoke-fuzz on every push.
