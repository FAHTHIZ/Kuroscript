# KuroScript compiler and runtime architecture

**Status:** current prototype plus target architecture.

## Current implementation (`0.1.0-dev`)

The repository contains a dependency-free C++17 executable. It is a vertical slice proving that source can be tokenized, parsed, compiled into Kuro bytecode, serialized, loaded, and executed.

```text
source (.kuro)
    -> lexer
    -> parser / AST
    -> bytecode compiler
    -> Kuro bytecode (.kbc)
    -> Kuro VM
    -> output / runtime diagnostics
```

The current bytecode format has a magic identifier, version, little-endian fields, typed constant tags, and basic length checks. It is a development format, not a stable ABI or a security boundary. Do not treat untrusted bytecode as sandboxed.

## Target architecture

Split the current single translation unit into independently tested libraries as the next architecture task.

```text
kuroc (compiler driver)
  ├─ source manager + diagnostics
  ├─ lexer
  ├─ parser + syntax tree
  ├─ name resolution + module loader
  ├─ type checker + generic/trait solver
  ├─ typed high-level IR
  ├─ lowering + middle-level IR
  ├─ optimization passes
  └─ backend interface
       ├─ Kuro bytecode backend
       ├─ native backend (LLVM is a candidate)
       └─ WebAssembly backend

kuro runtime
  ├─ bytecode verifier + VM
  ├─ memory/allocator interfaces
  ├─ strings + collections
  ├─ task scheduler + async runtime
  ├─ FFI boundary
  └─ platform abstraction

kuro toolchain
  ├─ project/build/package manager
  ├─ formatter + linter + test runner
  ├─ language server
  ├─ debugger adapter
  ├─ profiler + coverage
  └─ documentation generator
```

## Compiler stages

1. **Source manager:** file identity, UTF-8 policy, source spans, import graph, and stable diagnostic locations.
2. **Lexer:** deterministic tokenization, comments, escapes, numeric validation, and malformed-token recovery.
3. **Parser:** formal grammar, error recovery, AST construction, and syntax tests.
4. **Name resolution:** scopes, symbol tables, imports, visibility, overload sets, and duplicate/unknown-name errors.
5. **Type checker:** inference, generic constraints, nullability, trait resolution, and compile-time rejection of invalid operations.
6. **Typed IR:** explicit types and conversions, source mapping, and unambiguous semantics.
7. **Lowering/optimization:** control-flow graph, SSA-like representation, constant folding, dead-code elimination, bounds-check strategy, and validation.
8. **Backends:** bytecode first; native and WebAssembly later. Backends must share conformance tests.

## Generics pipeline (implemented)

Generic declarations are checked once with opaque type parameters (`TK::Param`) against their
bounds. Each use with concrete type arguments creates an instance: struct and enum instances get
substituted field and payload types, function instances are AST copies (`src/frontend/ast_clone.cpp`)
checked again with concrete types. Templates are never lowered; codegen and the C++ emitter only
see instances. Details and rationale: [generics.md](generics.md).

## Prelude (implemented)

`compile_source` (`src/driver/pipeline.cpp`) parses the root file and its imports breadth-first,
then appends the prelude (`src/prelude/*.kuro`, embedded into `kuro_core` by
`cmake/embed.cmake`) as the last module, under the virtual path `<prelude>/prelude.kuro`. Every
tool (run, build, check, LSP, REPL, doc, doctor) goes through `compile_source`, so they all see
the same declarations. Stack traces name prelude frames by that path. `is_builtin_source()` lets
tools skip it: `kuro doc` does not document it, and the language server does not navigate into it
or rename it. The prelude currently defines `Result<T, E>` (see [error-handling.md](error-handling.md)).

## VM requirements

The VM needs a verifier, well-defined call frames, stack limits, instruction budgets for embedding, integration with the final memory model, stack traces, and a stable host-function interface. The prototype does not yet implement these production features.

A verifier must reject invalid opcodes, malformed constants, impossible jumps, stack underflow, invalid call arity, and malformed function metadata before execution. Length checks alone are not sufficient for hostile bytecode.

## Native code generation

LLVM is a candidate because it provides IR processing, optimization, object generation, and target tooling. It should remain a backend implementation detail: KuroScript must own its grammar, semantic analysis, type rules, diagnostics, IR contracts, standard library, and toolchain.

Cranelift is another candidate. It is designed as an embeddable compiler backend and is used by Wasmtime, but its ecosystem is Rust-centric. Benchmark compile time, output quality, supported targets, build burden, and integration complexity before choosing.

## Editor intelligence

The language server should share the parser and semantic engine with the compiler. Target incremental updates, diagnostics, completion, hover, signature help, go-to-definition, references, rename, document symbols, formatting, code actions, and semantic tokens. Implement LSP instead of separate compiler integrations for each editor.

## Quality gates

- Unit tests for tokens, AST, type rules, IR transforms, and bytecode instructions.
- Golden tests for diagnostics and compiler output.
- End-to-end tests for source -> bytecode -> execution and source -> native output.
- Fuzz tests for lexer/parser/bytecode readers; malformed input must not crash the compiler.
- Conformance tests across backends.
- Sanitizers and static analysis for compiler/runtime implementation.
- Cross-platform CI before declaring a target supported.
- Reproducible builds, dependency pinning, signed releases, and a vulnerability response process.