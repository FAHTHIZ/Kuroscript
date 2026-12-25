# Kuro development roadmap

A stage is complete only when implementation, tests, documentation, and CI agree.

## Stage 0 — repository foundation

- [x] Create CMake-based C++17 project.
- [x] Implement lexer, parser, AST, bytecode compiler, and stack VM vertical slice.
- [x] Implement source/bytecode execution, bytecode serialization, and disassembly.
- [x] Add starter examples and black-box integration tests.
- [x] Document scope and provisional design decisions.
- [ ] Split the prototype into compiler, bytecode, runtime, and CLI libraries.
- [x] Add sanitizer and deterministic fuzz-smoke jobs. (ASan + UBSan CI; `tests/fuzz_smoke.py` exercises malformed source and mutated bytecode.)
- [ ] Add coverage-guided fuzz targets for the lexer/parser, bytecode deserializer/verifier and both backends.

## Stage 1 — language core

- [ ] Freeze a versioned grammar for the first alpha. (Draft published at `docs/language-reference-draft.md`; not yet a compatibility contract.)
- [x] Add user-defined functions, parameters, returns, lexical scopes, and call frames.
- [x] Add arrays, maps, structs, enums, pattern matching, and modules.
- [x] Implement symbol resolution and compile-time diagnostics.
- [x] Implement a sound static type checker with local inference.
- [x] Add generics and trait constraints (definition-checked, monomorphized; see `docs/generics.md`).
- [x] Explicit type arguments at calls (`f<Int>(x)`, `x.m<T>(y)`) and on types (`Maybe<Int>.Nothing`); generic functions as values.
- [x] Supertraits (`trait Greeter: Named + Eq`).
- [ ] Generics follow-ups: trait objects, associated types.
- [x] Error propagation: `Result<T, E>` in a built-in prelude and the postfix `?` operator (`docs/error-handling.md`).
- [x] `while let` loops over optionals.
- [x] `if`/`else` expressions and value-yielding `match` blocks.
- [ ] Error follow-ups: `Error` trait, conversion on `?`, `Result`-returning I/O built-ins.
- [ ] Formalize numeric widths, overflow, and Unicode.

## Stage 2 — runtime and systems capabilities

- [x] Decide and prototype the memory/ownership model: mutable value semantics, `var` parameters, static exclusivity (`docs/memory-model.md`).
- [x] Recursive structs and enums without an explicit box (`docs/memory-model.md`).
- [ ] Ownership follow-ups: consuming parameters and last-use moves, reference-count elision in the IR, non-copyable resource types.
- [ ] Add allocator APIs, arenas, collections, strings, and resource cleanup.
- [ ] Add FFI, explicit layout, atomics, and SIMD in controlled low-level boundaries.
- [ ] Add task primitives, structured concurrency, async I/O, and cancellation.
- [x] Add bytecode verification, VM stack traces and execution resource limits.
- [ ] Define and publish a supported VM embedding API.

## Stage 3 — compiler backends

- [ ] Define typed IR and backend contracts.
- [ ] Add optimization passes with correctness tests.
- [ ] Evaluate and select LLVM or Cranelift for native output.
- [ ] Produce executable native artifacts on supported desktop targets.
- [ ] Add WebAssembly/WASI output with capability-based host APIs.
- [ ] Add debug symbols, source maps, and backend conformance tests.

## Stage 4 — first-party toolchain

- [ ] Project manifests, workspaces, and incremental builds.
- [ ] Package manager with lockfile, checksums, caching, version resolution, and offline support.
- [ ] Formatter, linter, test runner, coverage, documentation generator, and toolchain doctor.
  (Done: formatter, lints, test runner, `kuro doc` with Markdown/HTML output, `kuro doctor`, REPL. Open: coverage.)
- [x] Core language server with completion, diagnostics, navigation, rename, formatting, quick fixes and inlay hints.
- [ ] Workspace-wide symbol/reference index, robust file watching/rename/delete handling, semantic tokens and background incremental analysis.
- [ ] Debug adapter, profiler, benchmark harness, and crash reports.
- [ ] Editor extensions and templates.

## Stage 5 — broad application and game ecosystem

- [ ] Stable C ABI and bindings generator.
- [ ] Networking, database, serialization, compression, crypto, and platform libraries.
- [ ] Windowing, input, audio, rendering integration, asset pipeline, and game math libraries.
- [ ] Hot-reload workflow, profiling integration, and frame/arena allocation patterns.
- [ ] Mobile/embedded targets only after cross-platform runtime and packaging are reliable.

## Release gates

- **Prototype:** small examples compile and execute; semantics may change.
- **Alpha:** core grammar and type system documented; diagnostics stable enough for feedback; tests cover language rules.
- **Beta:** multiple backends, package tooling, debugger basics, cross-platform CI, and migration policy.
- **1.0:** stable language specification, ABI policy, standard-library stability policy, security process, reproducible distribution, and supported platform matrix.

Do not call the language feature-complete until these release gates are met. A large feature list without conformance tests is not evidence of maturity.