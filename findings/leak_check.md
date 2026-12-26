# Memory-leak checking

parson is checked for leaks two independent ways. Both were clean on the full corpus grown by
the 5 x 4 h campaign.

## 1. In-harness per-input leak counter (always on, during fuzzing)

`harness/fuzz_parse.c` installs its own allocator pair (`fi_malloc`/`fi_free`) via
`json_set_allocation_functions` and keeps a live-allocation counter `g_live`. After every input
has been fully processed and freed, `test_one` aborts if `g_live != 0`
([fuzz_parse.c:454-457](../harness/fuzz_parse.c#L454)). Because this runs inside the AFL++
persistent loop, **every** input the fuzzer ever executed was leak-checked, including the
allocation-fault-injection paths (an input's bytes 1-2 force the Nth allocation to fail, which is
exactly where parsers tend to leak on cleanup). The 5 x 4 h campaign (~281 M executions, 0 crashes)
therefore also means **0 leaks on every path it reached**, counting only parson's own allocations.

## 2. Independent LeakSanitizer replay (this work)

`g_live` only accounts for allocations made through parson's hook functions. To catch anything that
accounting cannot see -- a leak in the harness itself, or any allocation that bypasses the hooks --
the corpus is also replayed through a plain-clang ASan build (`build/fuzz_lsan`, see `docker/build.sh`)
with `ASAN_OPTIONS=detect_leaks=1`. LeakSanitizer reports every heap block still unfreed at process
exit, regardless of allocator. AFL persistent mode cannot leak-check per input (one long-lived
process), so this uses the replay `main()` that frees per file and lets LSan report at exit.

Run it (LeakSanitizer is Linux-only, so inside the container):

```sh
docker/run.sh tools/replay_leak.sh runs/mac1/default/queue runs/mac2/default/queue \
  runs/mac3/default/queue runs/mac4/default/queue runs/mac5/default/queue
```

### Result

```
replaying 6249 inputs through build/fuzz_lsan ...
OK: no leaks on 6249 inputs
```

6249 inputs = the 45-file base corpus plus every queue entry discovered by the five 4 h runs.
No leaks reported by either mechanism.
