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
counts **135 accept/reject differences**. Each was classified by its first matching cause
(heuristic: an input can contain more than one), and every cause was then confirmed on a minimal
hand-written input against both parsers:

| Direction | Cause | Inputs | Minimal example | RFC 8259 verdict |
|---|---|---|---|---|
| parson accepts, cJSON rejects | trailing comma | 14 | `[1,]` -> parson `[1]` | invalid; parson is lenient |
| | **lone `-` at top level** | **10** | `-`, `-abc`, `- 1` -> parson `0` | **invalid; parson bug** |
| | nesting between cJSON's ~1000 and parson's 2049 | 7 | `seeds/deep_nesting_limit.json` | valid; limits are implementation-defined |
| cJSON accepts, parson rejects | duplicate key | 35 | `{"a":1,"a":2}` | allowed ("SHOULD be unique") |
| | malformed `\u` escape | 17 | `"\uZZZZ"` -> cJSON `""` | invalid; cJSON silently drops it |
| | leading zero | 14 | `00`, `-02` | invalid; parson correct |
| | raw control character in a string | 13 | `"a<0x07>"` | invalid; parson correct |
| | control byte used as whitespace | 13 | `<0x01>1` | invalid; parson correct |
| | exponent overflow | 12 | `1e400` -> cJSON `inf`, printed as `null` | parson's rejection is the safer choice |

### Real parson bug: a lone minus sign parses as the number 0

`json_parse_string("-")` returns the number `0` (likewise `--------`, `-abc`, `- 1`). In
`parse_number_value` (`parson.c:1107-1119`) `strtod` converts nothing, so `end - *string` is 0, and
`is_decimal(string, 0)` (`parson.c:412`) returns true because its checks need a length above 1 and its
loop never runs. The number is created from zero consumed bytes. Inside a container (`[-]`,
`{"a":-}`) the unconsumed `-` makes the enclosing parse fail, so it only shows at the top level,
where `json_parse_string` does not reject trailing data. cJSON rejects all of these. Reproducer:
`findings/bare_minus_parses_as_zero.c`.

This is **already known upstream**: open pull request kgabis/parson#232 (2026-11-01, not merged at
our pinned commit) describes the same lone-minus behaviour and fixes it. Our campaign rediscovered it
independently. The same PR also fixes the opposite error, parson **rejecting valid** numbers such as
`0e5` and `-0e-5` (cJSON accepts them). The oracle can detect that one too, but none of the 104
cJSON-only inputs is explained by it: 3 x 1 h of fuzzing never produced an input that isolates it.

### What the oracle cannot see

A differential oracle only sees where the two parsers *differ*. Both accept invalid JSON such as
`1.`, `-.5`, `[1.e5]` (lenient `strtod`), trailing data after a complete value (`1 x`), invalid
UTF-8 inside strings, and form feed as whitespace. Such shared leniency is invisible here. Upstream
pull request kgabis/parson#237 lists the number cases.

## Duplicate keys, in detail

### parson rejects duplicate-key objects; cJSON accepts them

```
{"a":1,"a":2}     -> parson=reject  cJSON=accept
```

parson's `json_object_add` (parson.c:606-609) looks the key up and returns `JSONFailure`
when it already exists, which fails the whole parse. cJSON keeps every member. RFC 8259
says names within an object **SHOULD** be unique but permits duplicates with unspecified
behaviour, so both are conformant; this is a design choice, not a bug. The oracle correctly
classifies it as accept/reject (not a crash). In the seed corpus it comes from
`seeds/dotted_keys.json`, which contains `"dup":1,"dup":2`.

## Status

Harness built and validated locally (`build/diff_repro`, macOS clang + ASan): agrees on
normal JSON, classifies deep nesting and duplicate keys without false crashes. A real
AFL++ campaign has now been run (3 x 1 h, `runs/diff1..3`): **0 semantic disagreements**
over ~107 M executions. Of the 135 accept/reject differences, 10 expose a real parson bug (lone
`-` parses as 0, known upstream as PR #232). The rest are leniency in one parser or the other, plus
implementation-defined limits. CI continues to run a short diff smoke-fuzz on every push.
