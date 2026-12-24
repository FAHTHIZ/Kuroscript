# KuroScript compiler, runtime and toolchain architecture

**Status:** describes the current `0.2.0-dev` implementation and separates it from the target architecture. A feature is current only when it is listed in [STATUS.md](../STATUS.md) and covered by the relevant tests.

## What KuroScript is today

KuroScript is an experimental, statically typed general-purpose language. Its compiler and first-party tools are written in C++17. One front end feeds two execution paths:

- **Bytecode:** compile to the versioned `.kbc` instruction format, structurally verify it, and execute it in the Kuro VM.
- **Native:** lower the checked program to C++17, then invoke a system GCC- or Clang-compatible C++ compiler to produce an executable.

The native path is not LLVM code generation yet. It is a C++ source backend with an embedded header-only runtime. There is no separate optimizing mid-level IR yet.

```text
source files (.kuro)
  |
  v
SourceManager + relative import loader + embedded prelude
  |
  v
Lexer -> recovering recursive-descent parser -> annotated AST
  |                                         |
  |                                         v
  |                              semantic checker
  |                              - name/scope resolution
  |                              - type checking and inference
  |                              - traits and generic instantiation
  |                              - exhaustiveness and lints
  |                                         |
  +----------------------+------------------+
                         |
               checked Program / AST
                   /           \
                  /             \
                 v               v
        bytecode generator     C++17 emitter
                 |               |
          .kbc serialization     generated .cpp
                 |               |
          bytecode verifier      system C++ compiler
                 |               |
              Kuro VM        native executable

The same compiler core is also used by:
  kuro check / test / fmt / doc / repl / lsp / doctor
```

## Repository components

| Component | Current source | Responsibility |
|---|---|---|
| Diagnostics and source files | `src/support/diag.*` | Source identities, byte-based spans, errors/warnings/help, caret rendering. |
| Syntax tree | `src/frontend/ast.hpp`, `ast_clone.cpp` | AST and semantic annotations shared by later stages; AST cloning for generic instantiation. |
| Lexer | `src/frontend/lexer.*` | Tokens, numeric and string literals, interpolation, comments/doc comments, automatic semicolon insertion. |
| Parser | `src/frontend/parser.*` | Recovering recursive-descent parser for declarations, statements, expressions, types and patterns. |
| Semantic types | `src/sema/types.*` | Interned type representations; pointer identity is used for type equality. |
| Semantic checker | `src/sema/checker.*` | Declarations, scopes, name resolution, inference, trait bounds, monomorphization, mutability/exclusivity, match exhaustiveness and lints. |
| Built-in signatures | `src/sema/builtins.hpp` and checker | Built-in callable names and types; matching implementations exist in both execution paths. |
| Bytecode and verifier | `src/backend/bytecode.*` | Versioned instructions, serialization/deserialization, structural verification, disassembly. |
| Bytecode lowering | `src/backend/codegen.*` | Lowers the checked AST to stack instructions and place paths. |
| Native emitter | `src/backend/cpp_emit.*` | Emits C++17 from the checked AST; it does not use an independent typed IR. |
| VM values and execution | `src/runtime/value.hpp`, `vm.*` | Runtime values, intrusive reference counting, copy-on-write, call frames, built-ins, stack traces and test execution. |
| Native runtime | `src/runtime/kuro_core.hpp`, `kuro_rt.hpp` | Header-only C++ runtime embedded into native builds. |
| Import/prelude pipeline | `src/driver/pipeline.*`, `src/prelude/*.kuro` | Loads relative imports, applies in-memory overlays, embeds/parses prelude files and invokes semantic checking. |
| Project scaffolding | `src/driver/project.*` | `kuro.toml` discovery/parsing, `kuro new`, project entry and target paths. The manifest parser is intentionally a strict TOML subset. |
| CLI and native build | `src/driver/main.cpp`, `native.*`, `doctor.*` | Command dispatch, source/native build, toolchain health checks. |
| Formatter/docs/REPL/LSP | `src/tools/*` | First-party developer tools sharing the compiler's parser and semantic model. |
| JSON-RPC | `src/support/json.*` | JSON support used by the language server. |

CMake currently builds the implementation as one static `kuro_core` library plus the `kuro` executable. The folders above are source-level boundaries; they are not yet independently versioned public libraries.

## Compilation pipeline

### 1. Source loading

`compile_source` in `src/driver/pipeline.cpp` registers the root source, resolves `import "relative-file.kuro"` relative to the importing file, and loads the reachable import graph breadth-first. The language server can supply in-memory overlays that take precedence over disk files.

The prelude sources are embedded into `kuro_core` at CMake build time. The pipeline parses them as ordinary KuroScript modules and appends them after user modules. The user's own conflicting type or value names take precedence according to the rules in [prelude.md](prelude.md).

This is a file-import model, not a package manager. There is no package registry, dependency resolver, lockfile, or workspace graph yet.

### 2. Lexing and parsing

The lexer tracks source spans and can preserve comments for doc generation and editor features. Newlines may become semicolons where a statement can end; continuation rules keep method chains together. Strings support interpolation, and comments beginning with `///` attach documentation to declarations.

The parser builds the AST and attempts recovery so one syntax error does not necessarily suppress diagnostics for the rest of a file. The AST records source spans and later receives resolved types, symbol references, slots and other semantic annotations.

### 3. Semantic analysis and generics

The checker builds declarations and symbols, resolves names/scopes and checks expressions/statements against interned types. It also performs local inference, mutability checks, compile-time constant evaluation, trait resolution, unreachable-code/unused warnings and exhaustive-match analysis.

Generics are definition-checked against opaque type parameters and their bounds. Concrete uses are instantiated and monomorphized before either backend sees them. Generic function instances are checked again with concrete types; generic struct/enum instances use substituted fields/payloads. See [generics.md](generics.md).

### 4. Bytecode path

The bytecode format is currently **version 4**. The loader accepts versions 2 through 4; version 1 from the original prototype is not supported. The format includes typed constants, functions, paths, type information, source files and test entries.

Deserialization validates format structure and input sizes. The structural verifier checks opcode/operand ranges, control-flow targets, stack-height consistency and call arity, and computes maximum stack requirements. The VM also applies configured frame/local/stack limits. These are compiler/runtime integrity checks—not an OS sandbox, capability system or security boundary for running hostile programs.

### 5. Native path

The native backend currently lowers the checked AST directly to C++17. The generated translation unit is compiled by `KURO_CXX`, then `c++`, `g++` or `clang++`. The shared native runtime headers are embedded into the `kuro` executable and written beside generated sources during a build.

This approach gives KuroScript a working native executable path without committing to a heavyweight backend dependency. It also creates work that must be addressed before a mature systems-language release: generated C++ is not a stable ABI, C++ compiler diagnostics are not fully mapped back to source, and target behavior depends on the installed compiler and standard library.

## Memory and error semantics

The implemented value model uses reference-counted heap objects with copy-on-write for aggregates. User code does not have first-class references. A `var` parameter is an explicit value-result operation: callers write `&place`, the checker enforces a local law of exclusivity, and the callee's final value is written back. This is **not** a Rust-style borrow checker and there are no user-visible lifetimes. Details: [memory-model.md](memory-model.md).

Recoverable failures are values: the prelude defines `Result<T, E>`, optional values represent absence, and postfix `?` propagates an error or missing optional. Bugs such as overflow, bounds errors and explicit panic are fail-fast runtime errors with stack traces. Details: [error-handling.md](error-handling.md).

## Editor integration

`kuro lsp` communicates over JSON-RPC stdio. It reuses the same compiler pipeline and semantic information as `kuro check`, rather than maintaining a separate keyword-based parser. Current features are documented in [editors.md](editors.md).

Open documents are held as overlays. When an overlay changes, open documents are reanalyzed so importers see updated declarations; when an overlay closes, importers are reanalyzed against the saved file on disk. The current server still has no persistent workspace-wide symbol index, incremental semantic IR, or robust background analysis queue. References/rename remain limited to the edited document's import closure.

## Quality gates and test strategy

The repository uses several complementary test layers:

- C++ unit tests for front-end/semantic rules.
- CLI integration tests for commands, errors, manifests, bytecode and editor protocol behavior.
- Documentation tests that type-check every fenced `kuro` example and compare expected output when documented.
- Backend conformance programs with golden stdout, stderr and exit code, run on the VM and—when a compatible C++ compiler is available—on native executables.
- CI build/test matrices for Linux, macOS and Windows, plus an AddressSanitizer/UBSan configuration.

A new language feature is not complete when parsing alone works. It needs defined semantics, checker rules, lowering on both backends, diagnostics, editor behavior where relevant, tests and documentation.

## Target architecture: build the missing foundations in order

Do not add a second language runtime or a large list of syntax features before stabilizing shared semantics.

1. **Versioned language specification.** Publish the actual grammar, operator precedence, evaluation order, integer/float rules, Unicode model, module visibility and compatibility policy. Keep a draft label until conformance tests prove it.
2. **Typed IR and control-flow representation.** Separate semantic checking from backend-specific lowering. Preserve source maps and make every IR pass verifiable.
3. **Correctness and fuzzing.** Add lexer/parser/bytecode fuzz targets, differential tests for VM/native behavior, and explicit evaluation-order and overflow conformance cases.
4. **Package/workspace foundation.** Extend manifests only after package identity, canonical paths, dependency constraints, lockfile format, checksums, cache behavior, offline mode and workspace resolution have a design. Avoid network downloads during an ordinary compile.
5. **Native backend decision.** Benchmark the current C++ emitter against LLVM and Cranelift on compile time, output performance, binary size, debug info, supported targets and build burden. Keep backend choice replaceable.
6. **Runtime and systems interfaces.** Specify resources/cleanup, allocator APIs, FFI and ABI stability, then concurrency and SIMD. Do not promise thread safety while reference counts are non-atomic.
7. **Editor/productivity layer.** Add workspace symbol/reference indexing, correct file watching/rename/delete handling, inlay hints, semantic tokens, test discovery, debug adapter and profiler.
8. **Distribution and ecosystem.** Add a standard library, package registry, reproducible releases, security policy and target support matrix only when the preceding contracts are stable.

LLVM ORC is one possible route for a future JIT, not a reason to couple the language front end to LLVM. Cranelift is another backend option. Neither should be selected by reputation alone; compare actual KuroScript workloads and integration cost first.

## Design references

- [Go language specification](https://go.dev/ref/spec) — compact formal grammar and language rules.
- [Cargo workspaces](https://doc.rust-lang.org/cargo/reference/workspaces.html) — package groups, shared lockfile and output directory.
- [Cargo lockfile rationale](https://doc.rust-lang.org/cargo/faq.html#why-have-cargolock-in-version-control) — reproducibility and dependency state.
- [Swift concurrency](https://docs.swift.org/swift-book/LanguageGuide/Concurrency.html) — structured concurrency and actor isolation.
- [Language Server Protocol](https://microsoft.github.io/language-server-protocol/) — standardized editor/server features.
- [LLVM ORC](https://llvm.org/docs/ORCv2.html) — modular JIT/linking architecture.
- [Cranelift](https://cranelift.dev/) — embeddable machine-code backend.
