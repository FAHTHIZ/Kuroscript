# KuroScript implementation status

This file is the honest record of what exists, what is in progress, and what is only planned.
A feature is listed as **done** only when it is implemented *and* covered by tests in CI.

## Done (implemented and tested)

| Component | Location | Tests |
|---|---|---|
| Diagnostics engine (file:line:col, caret rendering, help notes) | `src/support/diag.*` | `tests/unit/frontend_tests.cpp` |
| New lexer (Go-style automatic semicolons, string interpolation, hex/bin/oct, `///` doc comments) | `src/frontend/lexer.*` | front-end unit tests |
| New recovering recursive-descent parser (structs, enums, impl, match, closures, const, test blocks, imports) | `src/frontend/parser.*` | front-end unit tests |
| Static type checker with local inference, optionals (`T?`, `if let`, `??`), immutable `let` / mutable `var`, `var self` mutating methods, closures with immutable captures, constant evaluation with overflow detection, infinite-size type detection, missing-return analysis | `src/sema/*` | front-end unit tests |
| Exhaustiveness and unreachable-arm checking for `match` (Maranget usefulness algorithm) | `src/sema/checker.cpp` | front-end unit tests |
| Lints: unused variables, unreachable code, unused expression results | `src/sema/checker.cpp` | front-end unit tests |
| Bytecode v2: instruction set, little-endian serializer with hostile-input limits, structural verifier (operand ranges, jump targets, stack-height analysis, call arity), disassembler | `src/backend/bytecode.*` | `tests/test_cli.py` (round trip, corrupted file) |
| Code generator from the typed AST (place paths for nested mutation, move-out/write-back for `var self` methods, closures with captured copies, `match` lowering) | `src/backend/codegen.*` | integration tests |
| VM: reference-counted values with copy-on-write, checked Int arithmetic, bounds checks, stack traces, recursion limit, re-entrant closure calls for `map`/`filter`, `test` block runner | `src/runtime/*` | integration tests |
| `kuro` driver: `run`, `check`, `test`, `compile`, `disasm`, `version`, `help`; relative `import "file.kuro"` | `src/driver/*` | integration tests |

## In progress

- Native backend: typed AST lowered to C++17 and compiled by the system C++ compiler into a real executable.

## Planned (not implemented yet)

Generics, traits, async/await, structured concurrency, FFI, reflection, package manager and registry,
LSP server, formatter, debugger, WASM backend, self-hosting. See `docs/roadmap.md`.

## Known limitations

- Deeply nested values are destroyed and printed recursively; extremely deep structures can exhaust the native stack.
- The typed AST is the only IR; there is no separate optimizing mid-level IR yet.
- `.kbc` v1 files from the prototype are not readable by this toolchain (the format changed to v2).
