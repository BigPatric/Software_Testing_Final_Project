# Decision: Use Docker for the fuzzing toolchain

## Decision
Run AFL++, ASan and llvm-cov inside the official `aflplusplus/aflplusplus` Docker image instead of installing them on the host.

## Why Docker
- **Matched toolchain:** `afl-clang-fast`, `llvm-cov` and `llvm-profdata` all come from the same LLVM 20. No need to build AFL++ against the host's clang 22, and no coverage profile-format mismatch.
- **Reproducible:** both members use the identical image, which meets the proposal's "same machine, same harness, same build flags" requirement.
- **Fast setup:** no source build of AFL++ or LLVM, and nothing to install on the host.
- **Fair parallel runs:** `--cpuset-cpus` pins each of the 5 runs to its own core.
- **Low overhead:** on Linux, containers add almost no performance cost.

## Container version
| Item | Value |
|---|---|
| Image | `aflplusplus/aflplusplus:stable` |
| Digest (pin this) | `sha256:4616a24e6e6d78ee6610c1b05f8719536925e246df0f3a112e0f405e3b97c825` |
| Base OS | Ubuntu 24.04.5 LTS |
| AFL++ | 5.04a |
| clang / LLVM | 20.1.2 (`/usr/lib/llvm-20/bin`) |
| `llvm-cov`, `llvm-profdata` | In `/usr/lib/llvm-20/bin`, not on `PATH`. Add `ENV PATH=/usr/lib/llvm-20/bin:$PATH`. |

The `stable` tag can move, so always reference the digest.

## Known costs
- Both members need Docker installed.
- Use `--user $(id -u):$(id -g)` to avoid root-owned output files.
- AFL++ may need `AFL_SKIP_CPUFREQ=1` and `AFL_I_DONT_CARE_ABOUT_MISSING_CRASHES=1`, or a host `core_pattern` change.
