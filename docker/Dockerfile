# Pinned: aflplusplus/aflplusplus:stable (Ubuntu 24.04, AFL++ 5.04a, LLVM 20.1.2). See DECISION.md.
FROM aflplusplus/aflplusplus@sha256:4616a24e6e6d78ee6610c1b05f8719536925e246df0f3a112e0f405e3b97c825

# llvm-cov / llvm-profdata live here but are not on PATH in the stock image.
ENV PATH=/usr/lib/llvm-20/bin:$PATH

# Fail the build if coverage tools and the AFL++ compiler disagree on LLVM major version.
RUN test "$(llvm-profdata --version | grep -oP 'version \K[0-9]+' | head -1)" = \
         "$(afl-cc --version 2>&1 | grep -oP 'clang version \K[0-9]+' | head -1)"

WORKDIR /work
