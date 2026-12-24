# KuroScript language design: implemented baseline and open decisions

**Status:** design proposal, not a frozen language specification. This document separates semantics already implemented in `0.2.0-dev` from candidate future capabilities. The current implementation record is [STATUS.md](../STATUS.md); the current architecture and pipeline are described in [architecture.md](architecture.md).

## Product goal

KuroScript aims to grow from small scripts to serious applications, systems software and game projects. The goal is one coherent core language, a capable standard library, dependable tooling and libraries for different domains—not a claim that syntax alone can replace every framework or engine.

The language should be approachable for application code while retaining a credible path to native code, platform APIs and predictable real-time workloads. That second goal must be earned through runtime, ABI, allocator, FFI and profiling work; the current native backend is an early C++17 emitter, not yet a mature systems toolchain.

## Design principles

1. **Easy to read before clever to write.** Keep syntax compact, precedence predictable and diagnostics actionable.
2. **Strong rules, useful inference.** Static checking should make invalid states difficult to express; inference should reduce annotations without introducing surprising coercions.
3. **Errors should teach.** Diagnostics should identify source ranges, explain the violated rule, add context and offer safe fixes where possible.
4. **Safe by default, explicit at boundaries.** Ordinary code should not need pointers or unsafe operations. Low-level APIs must make ownership, allocation, layout and platform dependencies visible.
5. **One semantic model across targets.** VM and native execution must agree on evaluation order, overflow, strings, collections, errors and call semantics. A new backend is not complete until conformance proves this.
6. **Tooling is part of the language.** Compiler, formatter, linter, tests, docs, package/build tool, language server, debugger and profiler are first-party language deliverables.
7. **Interoperability matters.** Native libraries, C ABI and other compiled languages are essential for systems and game development.
8. **Do not add features by checklist.** Every feature must have a use case, specification, implementation, diagnostics, cross-backend tests and documentation.

## Implemented semantic baseline (0.2.0-dev)

These are implemented features, not promises about a future version.

### Types and data

- Primitive source types: `Int`, `Float`, `Bool`, `String`, plus `Void` as a function result type.
- The current runtime represents `Int` as a signed 64-bit integer and `Float` as a C++ `double`. Integer arithmetic and constant evaluation detect overflow. The precise numeric specification and stable compatibility policy still need to be frozen.
- Arrays `[T]`, maps `[K: V]`, structs, enums with payloads, function types and optional types `T?`.
- Map keys are currently limited to `Int`, `String` and `Bool`; maps are ordered by key.
- `null` is used for absence internally and is represented in the type system through optionals; it is not an unrestricted nullable pointer.
- Local type inference, explicit annotations, generic functions/types/methods, built-in traits and user-defined traits are implemented. Generic definitions are checked against bounds and instantiated by monomorphization.
- Pattern matching checks exhaustiveness and unreachable arms.
- The language does **not** currently implement slices as a distinct type, sets, tuples, user-defined operator overloading, trait objects or associated types. Explicit type arguments at calls (`empty<Int>()`) are implemented.

### Functions, modules and errors

- Functions, closures with immutable captures, methods, traits, structs, enums, constants, tests and file-relative imports are implemented.
- Declarations are currently visible to importing files; `pub` is reserved and emits a warning rather than defining a visibility boundary.
- Project manifests are a strict TOML subset. A package manager, dependency declarations, workspaces, version resolution and lockfiles do not exist yet.
- Recoverable failures use `Result<T, E>` and postfix `?`; absence uses optionals. Integer overflow, bounds failures and explicit panic are runtime failures with stack traces.
- Error conversion between different error types is not automatic; callers use `map_err` or convert explicitly.
- Resource-owning types and deterministic `defer`/destructor semantics are not implemented.

## Memory model: implemented decision

The active model is **mutable value semantics with copy-on-write**, documented in [memory-model.md](memory-model.md):

- User code has no first-class references or pointers.
- Heap aggregates are reference-counted and copied on mutation when shared.
- A `var` parameter is a value-result operation: the caller writes `&place`, the callee mutates its parameter, and the final value is written back.
- The checker enforces a local law of exclusivity for overlapping mutable places.
- Closures capture immutable copies. The current object model is designed to avoid reference cycles.

This is not a Rust-style borrow checker. The earlier idea of inferred lifetimes, user-visible borrowing, weak references and general shared-reference handles is **not** the implemented model and should not be mixed into the current semantics without a deliberate redesign.

Important limitations remain: reference counts are non-atomic; there are no consuming `sink` parameters or last-use moves; resource values cannot yet express unique, non-copyable ownership; and some recursive data structures need an array/map indirection. Do not claim concurrent sharing is safe merely because ordinary single-threaded value semantics are isolated.

## Concurrency: a future design area

No language-level async/task/channel system exists yet. Before adding syntax, define:

- structured task lifetimes and cancellation;
- whether an async function is a distinct function type and how errors propagate across suspension;
- actor or message-passing isolation for mutable state;
- what data can cross task boundaries, including a semantic equivalent of Swift's `Sendable`;
- atomic operations, memory ordering and the runtime scheduler;
- deterministic shutdown and cleanup of child tasks.

Swift's actor isolation and sendability are useful references, but should be evaluated against KuroScript's copy-on-write values and non-atomic reference counts. A first implementation should prefer message passing and explicit task ownership over unrestricted shared mutable state.

## Compile-time programming

Current constant evaluation is deliberately limited. Future work may include:

- a specified constant-expression subset and compile-time evaluation limits;
- compile-time parameters or generics before a macro system;
- hygienic macros only if real metaprogramming use cases demand them;
- source maps and inspectable generated output for any code-generation facility.

Do not ship arbitrary compile-time execution or macros before diagnostics, determinism, resource limits and tooling for generated code are designed.

## First-party developer experience

The implemented command family includes:

```text
kuro new       create a project
kuro run       compile and run on the VM
kuro build     emit and compile a native executable
kuro check     parse and type-check without running
kuro test      run test blocks
kuro compile   write a bytecode file
kuro emit-cpp  emit the native C++ translation unit
kuro fmt       format source
kuro doc       generate API documentation
kuro repl      interactive VM session
kuro lsp       start the language server
kuro doctor    diagnose the local toolchain and project
kuro disasm    inspect bytecode
```

Commands such as `kuro add`, `kuro update`, `kuro debug`, `kuro bench`, coverage and a package-aware workspace build are future deliverables, not current commands.

The language server currently offers diagnostics, hover, definition, references, rename, completion, signature help, document symbols, formatting and quick fixes. Its next important step is workspace-aware symbol/reference indexing and reliable file-change handling; a static keyword completion list is not a substitute for semantic tooling.

## Game and real-time development

KuroScript should make game development practical, not claim to replace an engine. Priorities include predictable allocation, arenas, SIMD, data-oriented layouts, job scheduling, FFI for graphics/audio/windowing/physics APIs, hot-reload-friendly module boundaries, debug symbols, deterministic builds and maintained domain libraries.

Rendering, physics, editors and asset tools should remain libraries or companion tools rather than being hardwired into the language syntax. Before making real-time claims, measure allocation behavior, worst-case latency, frame-time variance, startup, binary size and native code quality on representative game workloads.

## Candidate directions from other languages

- **Go:** compact grammar, straightforward packages and predictable command-line workflows. Its current specification is a useful example of a language specified in EBNF.
- **Rust/Cargo:** clear dependency identity, shared workspace lockfiles and deterministic dependency resolution. KuroScript should borrow the reproducibility properties, not reproduce every Rust type-system feature.
- **Swift:** value semantics, protocol-oriented generics, structured concurrency, actor isolation and sendability. Its concurrency safeguards are particularly relevant before KuroScript adds tasks.
- **Zig:** explicit allocator interfaces and compile-time programming for systems code. KuroScript should make allocation control available without forcing every beginner to manually manage it.
- **LLVM ORC / Cranelift:** backend infrastructure and executable code generation. Both are candidates to benchmark after KuroScript has a typed IR contract; neither should become the language's public semantic model.
- **LSP:** a single standardized editor protocol lets one compiler-backed semantic service support many editors. KuroScript should continue expanding its LSP implementation instead of building editor-specific parsers.

See [research-notes.md](research-notes.md) for references and detailed trade-offs.

## Non-goals

- Do not promise to outperform every specialist language in every workload.
- Do not put frameworks or engine-specific APIs into the language syntax.
- Do not invent a new package format, debugger protocol or editor protocol where a suitable standard exists.
- Do not ship unsafe features merely to increase the feature count.
- Do not declare a platform supported until CI, tests, packaging and documentation validate it.
- Do not call the language production-ready or feature-complete before its release gates are met.

## Open decisions and release-critical questions

1. **Language specification/versioning:** freeze grammar, precedence, evaluation order, numeric conversion, overflow behavior, string encoding/iteration and compatibility policy.
2. **Error model:** decide an `Error` trait/conversion policy, `Result`-returning I/O and resource cleanup. Keep recoverable failures distinct from bugs.
3. **Modules/packages:** define package identity, visibility, dependency constraints, lockfile schema, workspaces, source layout and offline behavior.
4. **Intermediate representation:** define a typed/control-flow IR with explicit evaluation order, source maps, verifier invariants and optimization pass contracts.
5. **Native backend:** compare the current C++ emitter, LLVM and Cranelift using real build time, runtime, binary size, debug quality and target coverage.
6. **Bytecode distribution:** decide whether `.kbc` is a stable public artifact or a versioned implementation detail. Current bytecode v4 accepts v2-v4 but is not yet a long-term compatibility promise.
7. **Unicode:** specify UTF-8 validity, code-point vs grapheme operations, normalization and byte APIs.
8. **Concurrency/memory:** define thread-safety and atomic reference-count behavior before sharing values between tasks.
9. **ABI/FFI:** define type layout, ownership transfer, errors, callbacks, symbol naming and version compatibility before advertising native interoperability.
10. **Security/reproducibility:** define bytecode resource limits, native build provenance, package checksums, compiler version policy and supported platform matrix.

A decision is complete only when the specification, implementation, tests and docs agree. The roadmap in [roadmap.md](roadmap.md) tracks implementation sequencing.
