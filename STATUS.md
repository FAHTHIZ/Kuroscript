# KuroScript implementation status

This file is the honest record of what exists, what is in progress, and what is only planned.
A feature is listed as **done** only when it is implemented *and* covered by tests in CI.

## Done (implemented and tested)

| Component | Location | Tests |
|---|---|---|
| v0.1 prototype interpreter (lexer, parser, bytecode VM, `.kbc` v1) | `src/kuro.cpp` | `tests/test_cli.py` |
| Diagnostics engine (file:line:col, caret rendering, help notes) | `src/support/diag.*` | `tests/unit/frontend_tests.cpp` |
| New lexer (Go-style automatic semicolons, string interpolation, hex/bin/oct, `///` doc comments) | `src/frontend/lexer.*` | front-end unit tests |
| New recovering recursive-descent parser (structs, enums, impl, match, closures, const, test blocks, imports) | `src/frontend/parser.*` | front-end unit tests |
| Static type checker with local inference, optionals (`T?`, `if let`, `??`), immutable `let` / mutable `var`, `var self` mutating methods, closures with immutable captures, constant evaluation with overflow detection, infinite-size type detection, missing-return analysis | `src/sema/*` | front-end unit tests |
| Exhaustiveness and unreachable-arm checking for `match` (Maranget usefulness algorithm) | `src/sema/checker.cpp` | front-end unit tests |
| Lints: unused variables, unreachable code, unused expression results | `src/sema/checker.cpp` | front-end unit tests |

## In progress

- Bytecode v2 code generator, verifier, serializer and VM built on the new checker (replaces the prototype VM).
- Native backend: typed AST lowered to C++17 and compiled by the system C++ compiler into a real executable.

## Planned (not implemented yet)

Generics, traits, async/await, structured concurrency, FFI, reflection, package manager and registry,
LSP server, formatter, debugger, WASM backend, self-hosting. See `docs/roadmap.md`.
