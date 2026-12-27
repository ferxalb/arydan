# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

The binding rules are in AGENTS.md. This file only adds commands and orientation.

@AGENTS.md

## Commands

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release                          # configure
cmake -S . -B build-sanitizer -DCMAKE_BUILD_TYPE=Debug -DSANITIZE=ON    # ASan + UBSan
cmake --build build --parallel 4

ctest --test-dir build -N                                 # list the suites
cmake --build build --target core_test                    # ctest does not rebuild
ctest --test-dir build --output-on-failure -R '^core$'    # one suite

cmake -P tooling/public.cmake    # publication check, quick
cmake -P tooling/gates.cmake     # everything, in build-release and build-sanitizer

build/erydan check examples/calculate.ery --json    # also: inspect, run
build/erydan build examples/calculate.ery --backend c --out program
```

* `tests/profiles.cmake` lists every suite; an unlisted one fails the configure.
* Anchor `-R` patterns: `memory` alone also matches `memory_native`, `campaign_memory` and `forged_memory`.
* Suite and target names can differ. `add_test` in CMakeLists.txt gives the target. Suites driven by a `.cmake` script also need `erydan` and their generator, so build everything for those.
* There is no filter within a suite. To isolate one program, write it to an `.ery` file and use the driver.
* Warnings are errors, `-Wconversion` and `-Wshadow` included. There is no separate lint step. Format C with clang-format, LLVM style.
* Source files are listed by hand in CMakeLists.txt. A new suite also gets a line in tests/profiles.cmake.
* `--backend native` links only for the host: `--target x86_64-linux` on Linux x86_64, `--target x86_64-macos` on macOS x86_64. `--native` always means Linux. Any host makes objects and libraries for both, and `--no-linker` files for Linux.
* tests/defects.cmake, larger campaigns and comparison of two builds are run by hand. See DEVELOPMENT.md.

## How the pieces fit

```text
source -> frontend (+ semantic) -> EryIR -> validate -> interpreter
                                                     -> C emitter -> host C compiler
                                                     -> native backend -> witness -> ELF object -> linker
```

* **One pass, no syntax tree.** The frontend infers types, tracks ownership and lowers to EryIR while it parses. A function may be read a second time when its body changes what its header means, so parser state must be undoable (`Mark`).
* **Every safety property is proved more than once, on purpose.** The parser proves it to give diagnostics, the validator proves it again from EryIR alone, and the witness proves it again from the final machine code. Similar logic in frontend/apart.c, ir/separate.c and backend/check is not duplication to factor out.
* **The native generator is not trusted.** compiler/backend/native produces bytes and a claim about them, and compiler/backend/check decodes the bytes and accepts or refuses. A refused function is made once more with every check. A second refusal is E505. A new optimization therefore needs a rule in both places.
* **The interpreter defines the meaning.** Both backends must match its values, trap codes and spans. The generated-program tests compare them all with an evaluator of their own.
* **A new EryIR operation touches** the frontend, ir/rules.c and usually ir/flow.c, the interpreter, backend/c, backend/native and backend/check, then docs/internals/ir.md and the tests.

HANDOFF.md is ordered newest first. Where sections disagree, the upper one holds.
