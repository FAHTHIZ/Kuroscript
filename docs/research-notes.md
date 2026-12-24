# Research notes: lessons from established languages

These notes are design inputs, not a feature checklist to copy. A language becomes useful through the interaction of semantics, compiler quality, standard libraries, packaging, diagnostics, documentation, and community ecosystem.

## Comparative study

| Language / ecosystem | Strength worth studying | Lesson for KuroScript | Risk to avoid |
|---|---|---|---|
| Rust | Ownership and borrowing provide memory-safety guarantees without a tracing garbage collector; Cargo and compiler diagnostics are central to the experience. | Treat safety and first-party tooling as core language features, not add-ons. | Ownership concepts can impose a steep learning curve if users must understand lifetimes too early. |
| Go | Compact specification, fast native compilation, garbage collection, packages, and built-in concurrency primitives. | Keep the grammar small and standard workflows predictable. | A runtime-managed memory model may not suit every real-time or low-level workload. |
| Zig | Explicit allocators and compile-time evaluation give systems programmers direct control. | Expose resource costs and make compile-time computation deliberate. | Requiring low-level allocation decisions everywhere can make ordinary code verbose. |
| Swift | Value semantics, protocols, generics, ARC, and explicit memory-safety rules. | Study value/reference distinctions and strong abstractions for library design. | ARC and ownership rules need simple, consistent behavior across APIs. |
| Kotlin | Null safety, coroutines, pragmatic syntax, and multiple compilation targets. | Make nullability visible to the type system and make async code readable. | Multiplatform support can become complex if target differences leak into every API. |
| Python | Readable syntax, interactive use, broad standard library, and a straightforward extension interface. | First-run experience, REPL, and batteries-included libraries matter greatly. | Dynamic runtime errors and distribution/package environment complexity can limit large systems. |
| TypeScript / JavaScript | Static analysis layered onto a widely used language, strong editor integration, and a mature web ecosystem. | Make type information available to tools continuously; autocomplete needs a semantic engine. | A language should define clear runtime semantics rather than rely on editor-only assumptions. |
| C# / .NET | Rich type system, nullable analysis, pattern matching, async programming, mature tooling and runtime services. | Use excellent diagnostics, analyzers, debugger integration, and high-level abstractions without losing lower-level escape hatches. | A large platform surface can overwhelm new learners unless the core path remains coherent. |
| C / C++ | Direct native interop, predictable data layout, mature platform support, and enormous library ecosystems. | A stable ABI and practical FFI are essential for systems and game development. | Avoid inheriting legacy complexity and undefined behavior as default language semantics. |

## Toolchain research

### Language server and editor completion

The Language Server Protocol standardizes communication between editors and language-specific servers. One Kuro language server should provide completion, hover, signature help, diagnostics, go-to-definition, references, rename, document symbols, code actions, and formatting to multiple editors. Completion must be based on the same parser, resolver, and type checker used by the compiler; a static keyword list is not meaningful autocomplete.

Reference: https://microsoft.github.io/language-server-protocol/

### Parsing and incremental tooling

Tree-sitter demonstrates the value of incremental parsing: editors can update syntax trees on each keystroke and retain useful structure even when a file is temporarily incomplete. It may be useful for syntax highlighting and editor responsiveness, but the compiler's semantic parser/type checker remains authoritative.

Reference: https://tree-sitter.github.io/tree-sitter/

### Native compilation

LLVM provides reusable intermediate-representation processing, optimizers, object generation, and multiple target backends. It is a plausible native backend for a C++-implemented frontend. Cranelift is another embeddable backend, designed around frontend-generated IR and used in Wasmtime. Kuro should own its frontend, semantics, typed IR contracts, diagnostics, and language-specific optimization policy regardless of backend choice.

References: https://llvm.org/docs/ and https://cranelift.dev/

### Portable execution

WASI provides system APIs for WebAssembly programs and a component model designed for composable interfaces. It is a useful target for sandboxed plugins, command-line tools, and portable modules. Kuro must still define its own capability model, runtime limits, and security boundary rather than treating WebAssembly alone as a complete sandbox policy.

Reference: https://github.com/WebAssembly/WASI

## Recommended synthesis

1. From Python: make the first program and REPL effortless; ship a useful standard library.
2. From Go: keep syntax and everyday project structure small and consistent.
3. From Rust: pursue compile-time safety, explicit error handling, high-quality diagnostics, and a unified package/build workflow.
4. From Zig: expose allocation and compile-time computation when performance or systems control requires it.
5. From Swift and Kotlin: prioritize type inference, null safety, composable abstractions, and readable asynchronous code.
6. From TypeScript and LSP: treat editor intelligence as a semantic service that shares compiler knowledge.
7. From C/C++ and LLVM: keep native interoperability and target-specific compilation practical.
8. From WebAssembly/WASI: support portable, capability-oriented modules as one deployment target.

## Main conclusion

KuroScript should not try to copy every feature from every language. Its differentiator should be a simple learning path over a rigorous type and memory model, with a unified toolchain that makes advanced capabilities discoverable. The first alpha should prove the language core before adding ambitious libraries or a large feature surface.

## Primary references

- Rust Book: https://doc.rust-lang.org/book/
- Go language specification: https://go.dev/ref/spec
- Zig language reference: https://ziglang.org/documentation/master/
- Swift language guide: https://docs.swift.org/swift-book/documentation/the-swift-programming-language/
- Kotlin language specification: https://kotlinlang.org/spec/introduction.html
- Python tutorial and standard library: https://docs.python.org/3/tutorial/
- TypeScript Handbook: https://www.typescriptlang.org/docs/handbook/intro.html
- C# language reference: https://learn.microsoft.com/dotnet/csharp/language-reference/
- LSP specification: https://microsoft.github.io/language-server-protocol/
- Tree-sitter: https://tree-sitter.github.io/tree-sitter/
- LLVM: https://llvm.org/docs/
- Cranelift: https://cranelift.dev/
- WASI: https://github.com/WebAssembly/WASI/

## Current reference snapshot — 24 December 2026

The following official references were rechecked while reviewing KuroScript's current implementation. They are design inputs, not a mandate to clone another language.

### Grammar and package lifecycle: Go and Rust

The current Go specification identifies itself as language version **go1.28 (12 November 2026)** and writes syntax in an EBNF-style grammar. That is a useful model for KuroScript's next release gate: publish a versioned grammar, tie each production to parser tests, and make syntax changes reviewable. Keep grammar and semantic rules separate; a grammar alone does not define evaluation order, typing or runtime behavior.

References:
- Go 1.28 language specification: https://go.dev/ref/spec
- Go workspace tutorial: https://go.dev/doc/tutorial/workspaces

Cargo's workspace model gives member packages a shared lockfile and common build-output directory. Its lockfile records a successful dependency resolution so later builds can use the same dependency versions. KuroScript should adopt the reproducibility property before it adopts a registry: package identity, version constraints, integrity checks, a lockfile, offline mode and workspace semantics must be designed together. Do not start with an installer that downloads an unpinned source tree.

References:
- Cargo workspaces: https://doc.rust-lang.org/cargo/reference/workspaces.html
- Cargo lockfile rationale: https://doc.rust-lang.org/cargo/faq.html#why-have-cargolock-in-version-control

### Compile-time capabilities and allocation: Zig

Zig's current reference documents compile-time parameters and compile-time function execution as core language constructs. Its allocator convention makes allocation explicit: functions that need memory accept an allocator, and callers can choose a general allocator, fixed buffer or arena based on workload. The Zig build system also integrates package management, filesystem watching, fuzzing, parallel build steps and caching.

For KuroScript this suggests a staged approach, not immediate adoption of Zig's memory model:
1. Keep today's beginner-friendly copy-on-write defaults.
2. Design opt-in allocator-aware containers and frame/request arenas for real-time or high-volume code.
3. Make allocation failure explicit at API boundaries.
4. Add compile-time function evaluation only after evaluation budgets, side-effect rules, diagnostics and reproducible results are specified.

References:
- Zig language reference: https://ziglang.org/documentation/master/
- Zig build system: https://ziglang.org/documentation/master/build.html

### Concurrency safety: Swift

Swift's structured concurrency model explains how asynchronous operations suspend without tying up a thread, while actors and isolation protect shared mutable state. Its `Sendable` contract is checked semantically: value types composed of sendable members, immutable references, or references that internally synchronize can cross concurrency domains safely.

KuroScript currently has non-atomic reference counts and no async runtime. Do not add `async`/tasks until the runtime can define:
- which values may cross task boundaries;
- whether copying a value is enough to make a transfer independent;
- actor/isolation rules for shared mutable state;
- how task cancellation and child lifetimes work;
- whether VM/native runtimes have identical scheduling and error behavior.

References:
- Swift concurrency: https://docs.swift.org/swift-book/LanguageGuide/Concurrency.html
- Swift `Sendable`: https://developer.apple.com/documentation/swift/sendable

### Editor protocol: LSP

The official Language Server Protocol site now identifies **3.18** as the latest specification. KuroScript's current server implements a subset associated with its LSP 3.17-era design. It already supports core semantic features, but it does not yet implement a workspace-wide symbol index, pull diagnostics, semantic tokens, inlay hints or full workspace file-operation handling.

The next useful LSP work is not adding dozens of isolated request handlers. It is making the semantic model workspace-aware and ensuring that imports, file changes, renames and edits invalidate all dependent information consistently. Then add workspace symbols, semantic tokens and inlay hints from that shared model.

Reference: https://microsoft.github.io/language-server-protocol/

### Native code generation: LLVM ORC and Cranelift

LLVM ORC is a modular JIT/linking API: it can compile LLVM IR, link object files, resolve symbols and support eager or lazy materialization. It is a strong candidate if KuroScript eventually needs an LLVM-based JIT or debugger expression engine, but it is more than a drop-in replacement for the current C++ emitter.

Cranelift describes itself as an embeddable machine-code backend that consumes an IR supplied by a frontend. Its focus on fast compilation and a relatively compact backend makes it a separate candidate for ahead-of-time or JIT compilation.

A backend selection should be a measured engineering decision. First define KuroScript's own typed IR and source-map contract, then compare C++ emission, LLVM and Cranelift on:
- compile latency and incremental rebuild cost;
- generated runtime speed on the existing benchmark suite and representative game workloads;
- binary size and startup time;
- debug symbols, source stepping and stack traces;
- target coverage, cross-compilation and build/distribution burden.

References:
- LLVM ORC design: https://llvm.org/docs/ORCv2.html
- Cranelift: https://cranelift.dev/

## Revised implementation priorities from the research

1. Correct and specify evaluation order, numeric semantics, string behavior and cross-backend equivalence.
2. Publish a versioned draft grammar and semantic reference backed by conformance tests.
3. Add deterministic fuzz/property tests for lexing, parsing, bytecode loading and the two execution backends.
4. Introduce a typed IR with explicit control flow and source maps.
5. Design package/workspace identity and lockfile behavior before building a public package registry.
6. Add explicit allocation/resource APIs as opt-in systems features before introducing a new ownership system.
7. Specify thread-safety, sendability and cancellation before async/structured concurrency.
8. Grow the LSP around a workspace index and shared semantic snapshots; add modern protocol features only when backed by correct compiler data.

This ordering intentionally favors semantic reliability and a reproducible toolchain over a rapid increase in surface syntax.
