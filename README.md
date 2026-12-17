# KuroScript

An experimental general-purpose programming language. The long-term goal is one approachable language for applications, automation, systems software, and game development, supported by a complete compiler, runtime, standard library, package system, and developer toolchain.

> Status: early prototype (`0.1.0-dev`). Syntax and bytecode are provisional. This is a working first slice, not a production-ready language.

## What exists now

The dependency-free C++17 prototype includes its own lexer, parser, AST, bytecode compiler, versioned bytecode file format, stack virtual machine, disassembler, and line-oriented REPL.

Implemented: `let` variables, reassignment, numbers, strings, booleans, `null`, arithmetic, comparisons, short-circuit logic, `if`/`else`, `while`, `print()`, `len()`, `type()`, source diagnostics, `.kbc` compilation/execution, and disassembly.

Not implemented yet: user functions, static type checking, structs/enums, generics, modules, async/concurrency, native machine-code output, standard library, package manager, debugger, formatter, LSP/autocomplete, and game libraries. These are planned, not current features.

## Build

Requirements: C++17 compiler, CMake 3.16+, and Python 3 for integration tests.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build --output-on-failure
```

## Use

```sh
kuro run examples/hello.kuro
kuro check examples/hello.kuro
kuro compile examples/hello.kuro -o hello.kbc
kuro run hello.kbc
kuro disasm hello.kbc
kuro repl
```

Example:

```kuro
let language = "KuroScript";
print("Hello from " + language + "!");
let width = 6;
let area = width * width;
if (area == 36) {
    print("The condition is true.");
}
let counter = 0;
while (counter < 3) {
    print(counter);
    counter = counter + 1;
}
```

Statements currently end in semicolons. Blocks use braces. Conditions must be `Bool`; implicit truthiness is not supported.

## Design direction

The proposed production language is statically typed with local type inference, explicit error handling, null safety, strong diagnostics, and a safe-by-default memory model. The ownership/allocator model is not frozen until it has been formally designed and tested. The long-term toolchain includes native and WebAssembly targets, standard library, reproducible package/build manager, LSP, formatter, linter, test runner, docs generator, debugger, profiler, FFI, and game-development libraries.

See [language design](docs/language-design.md), [architecture](docs/architecture.md), [research notes](docs/research-notes.md), and [roadmap](docs/roadmap.md).

## Design references

- Rust: https://doc.rust-lang.org/book/
- Go: https://go.dev/ref/spec
- Zig: https://ziglang.org/documentation/master/
- Swift: https://docs.swift.org/swift-book/documentation/the-swift-programming-language/
- Kotlin: https://kotlinlang.org/docs/home.html
- Language Server Protocol: https://microsoft.github.io/language-server-protocol/
- LLVM: https://llvm.org/docs/
- WASI: https://github.com/WebAssembly/WASI

Feature claims must be backed by implementation, tests, and documentation. A large feature list without conformance tests is not evidence of maturity.