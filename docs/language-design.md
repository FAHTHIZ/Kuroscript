# KuroScript language design: goals and open decisions

**Status:** proposal, not a frozen language specification.

## Product goal

KuroScript aims to grow from small scripts to serious applications, systems software, and game projects. The goal is one coherent core language with a capable standard library, dependable tooling, and libraries for different domains—not a claim that built-in syntax alone can replace every framework or engine.

## Design principles

1. **Easy to read before clever to write.** Use a compact set of consistent constructs, conventional punctuation, predictable precedence, and clear diagnostics.
2. **Strong rules, useful inference.** The proposed production language is statically typed with local type inference. Inference should reduce annotations, not permit surprising coercions.
3. **Errors should teach.** Diagnostics should identify the exact source range, explain the violated rule, provide context, and offer safe fixes where possible.
4. **Safe by default, controllable when necessary.** Ordinary code should receive memory, type, and concurrency safety guarantees. Systems code still needs explicit allocation, layout, FFI, SIMD, and platform access.
5. **One semantic model across targets.** Bytecode, native, and WebAssembly targets should agree on types, overflow, strings, errors, and concurrency where supported.
6. **Tooling is part of the language.** Compiler, package/build tool, formatter, linter, tests, documentation, language server, debugger, and profiler are first-party deliverables.
7. **Interoperability matters.** A general-purpose language needs a documented ABI and a safe way to call existing native libraries.

## Proposed core capabilities

### Types and data

- Primitive types: `Bool`, fixed-width signed/unsigned integers, floats, `Char`, `String`, and `Byte`.
- Arrays, slices, dynamic arrays, maps, sets, tuples, and ranges.
- User-defined `struct` and `enum` types with exhaustive pattern matching.
- Generic types and functions constrained by traits/interfaces.
- Explicit nullable values (`Option<T>` or equivalent); no implicit null dereference.
- Local type inference, with explicit annotations available for public APIs and complex boundaries.

### Functions and composition

- First-class functions and closures with explicit capture rules.
- Methods, traits/interfaces, and predictable operator overloading.
- Modules and packages with explicit visibility and import rules.
- Explicit result values for recoverable errors and well-defined resource cleanup.

## Memory model: major design decision

Do not combine garbage collection, reference counting, ownership, and arenas as unrelated features. That would create several competing lifetime models for users to memorize.

The proposal to test is:

- Safe ownership by default, with compiler-checked borrowing where references must not outlive owners.
- Inferred lifetimes in ordinary cases; explicit notation only at API boundaries where needed.
- Value types for small copyable data and owned heap values for larger resources.
- Explicit allocator contexts for libraries and performance-sensitive subsystems, with a convenient default for ordinary application code.
- Region/arena allocation as a first-class library facility for frame-based and batch workloads.
- Shared ownership through explicit handles, with weak references for cycle-aware relationships.
- Unsafe operations isolated in visibly marked blocks and audited FFI boundaries.

This is not yet a language guarantee. Validate it with a CLI, server, editor model, and game-style frame loop before committing to it.

## Concurrency

- Structured concurrency so child tasks have clear lifetimes.
- `async` / `await` for asynchronous I/O without forcing every program to use an async runtime.
- Channels and tasks for message passing.
- Explicit synchronization primitives and atomics for shared state.
- Static restrictions on unsafe cross-thread references where the memory model can prove them.

## Compile-time programming

- Constant evaluation for expressions and pure functions.
- Generics and compile-time parameters before adding a macro system.
- If macros are added, require hygienic expansion, source mapping, and readable diagnostics.
- Generated code must be inspectable and debuggable.

## First-party developer experience

Target command family:

```text
kuro new       create a project
kuro run       build and run a project
kuro build     compile a project
kuro check     type-check without a final binary
kuro test      discover and run tests
kuro fmt       format source
kuro lint      run static checks
kuro add       add a package dependency
kuro update    update dependencies under policy
kuro doc       build API documentation
kuro lsp       start the language server
kuro debug     launch a debug session
kuro bench     run benchmarks
kuro clean     remove generated artifacts
kuro doctor    diagnose the local toolchain
```

Autocomplete depends on an incremental parser, semantic index, type information, and package graph. The language server should implement LSP so one implementation works across editors.

## Game and real-time development

KuroScript should make game development practical, not claim to replace an engine. Priorities include predictable allocation, arenas, SIMD, data-oriented layouts, job scheduling, FFI for graphics/audio/windowing/physics APIs, hot-reload-friendly module boundaries, debug symbols, deterministic builds, and maintained game libraries.

Rendering, physics, editors, and asset tools should remain libraries or companion tools rather than being hardwired into the language syntax.

## Non-goals

- Do not promise to outperform every specialist language in every workload.
- Do not put a large framework into the syntax or compiler core.
- Do not invent a new build, debug, or editor protocol when a reliable open standard is suitable.
- Do not ship unsafe features merely to increase the feature count.
- Do not declare a platform supported until CI, tests, packaging, and documentation validate it.

## Open decisions

1. ~~Exact ownership and shared-reference model.~~ Resolved: mutable value semantics without
   first-class references; `var` parameters with a static law of exclusivity. See
   [memory-model.md](memory-model.md).
2. Integer overflow policy and checked-arithmetic defaults.
3. Error syntax and resource-cleanup semantics.
4. Module/package boundaries and package identity rules.
5. ~~Generic monomorphization versus runtime representation trade-offs.~~ Resolved: definition-checked
   generics compiled by monomorphization; a dictionary-passing fallback is reserved for separate
   compilation of packages. See [generics.md](generics.md).
6. Native backend and minimum supported targets.
7. Whether bytecode becomes a stable distribution format or remains a VM implementation detail.
8. Unicode strings, grapheme iteration, and byte-oriented APIs.