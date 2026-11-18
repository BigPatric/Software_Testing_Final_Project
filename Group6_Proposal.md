# Software Testing Final Project Proposal

**Group 6: 112550054 & 112550018**

**Category 2: Security Testing and Vulnerability Discovery (Fuzz Testing)**

# Introduction

Fuzz testing has become one of the most widely used techniques for finding bugs and security vulnerabilities in software. parson is a lightweight JSON library written in C that supports parsing, building, and serializing JSON, as well as dot-notation access to nested values (e.g., obj.a.b). Because it is written in C, memory-safety bugs in parson can lead to serious security issues in the programs that use it. Unlike many popular JSON libraries, parson is not part of Google's OSS-Fuzz continuous fuzzing service and has no fuzzing harness in its repository, so it has received relatively little fuzz testing.

In this project, we will fuzz the parson library. Our goals are to learn how to set up and run an effective fuzzing campaign and, along the way, to try to discover vulnerabilities in the library. The project focuses only on fuzzing; other testing methods are out of scope.

# Implementation Plan

The project has three stages: generating the seed corpus, implementing the fuzzing harness, and fuzzing the library.

1. **Generate the seed corpus.** Large language models are now capable of producing realistic, structured inputs. We plan to use AI agents to generate a large, high-quality set of JSON seed inputs.  
2. **Implement the harness.** To automate fuzzing, we will write a harness: the code that takes each mutated input from the fuzzer and passes it to the cJSON functions under test.  
3. **Fuzz the library.** We will run multiple fuzzing campaigns with AFL++. We will then measure the line and branch coverage of parson reached by the inputs AFL++ saves, using llvm-cov. We expect to reach high code coverage and, ideally, to uncover some bugs.

# 

# 

# Tools

* **AFL++**: a coverage-guided fuzzer. It mutates inputs, runs the harness on each one, and keeps inputs that reach new code or cause crashes. We will compile the harness with AFL++'s compiler wrapper (afl-clang-fast).  
* **AddressSanitizer (ASan)**: a compiler feature that detects memory errors such as buffer overflows and use-after-free while the program runs. We will enable it in the fuzzing build so that silent memory bugs become detectable crashes.  
* **llvm-cov and llvm-profdata**: LLVM's source-based code coverage tools. We will build a separate coverage-instrumented version of the harness with clang, replay the inputs saved by AFL++ through it, and use llvm-cov to report line and branch coverage and to show which parts of parson were never reached.

# Evaluation Method

Because fuzzing is random, results vary from run to run. To make our results reliable:

* We run AFL++ with our AI-generated seed corpus **5 times**, with a **fixed time budget** per run, on the same machine with the same harness and build flags.  
* For each run, we record **line and branch coverage** (llvm-cov), the **number of unique crashes**, and the **time to first crash**.  
* We report the **median and range** across runs, following the guidelines of Klees et al., "Evaluating Fuzz Testing" (CCS 2018).

# Division of Work

* **Member 1 (Seed corpus):** Research prompting methods and use AI agents to generate seeds; clean and minimize the corpus; use coverage reports to find parts of parson the seeds miss and generate new seeds for them.  
* **Member 2 (Harness and analysis):** Write the harness; set up the AFL++ \+ ASan fuzzing build and the llvm-cov coverage build; collect coverage data; deduplicate, minimize, and analyze crashes.  
* **Both:** Run the fuzzing campaigns and write the final report.

# 

# 

# 

# 

# Timeline (6 Weeks)

| Week | Member 1 | Member 2 |
| :---- | :---- | :---- |
| 1 | Study parson's API and JSON edge cases; design prompts | Set up AFL++, clang, and LLVM; build parson |
| 2 | Generate the first AI seed corpus | Write the harness; build the fuzzing (ASan) and coverage versions |
| 3 | Minimize the corpus; refine prompts based on coverage gaps | Run short pilot fuzzing runs; produce the first coverage report |
| 4 | Final fuzzing campaigns (5 runs), using the final corpus | Final fuzzing campaigns (5 runs); start crash triage |
| 5 | Measure coverage of each run | Deduplicate and analyze crashes; report confirmed bugs to the maintainers |
| 6 | Write the report and prepare the presentation | Write the report and prepare the presentation |

 

 

