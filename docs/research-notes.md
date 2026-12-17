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