# KuroScript

An experimental, statically typed, general-purpose programming language with a bytecode VM
for fast iteration and a native backend that produces real executables.

> Status: `0.2.0-dev`. The core language, both backends and the first tools work and are
> tested in CI, but KuroScript is **not production-ready**: there is no
> package manager and there are no standard library modules yet. [STATUS.md](STATUS.md) is the honest,
> itemised record of what is done, in progress and planned.

## A short tour

```kuro
// Structs, enums with payloads, exhaustive match, optionals, closures.
struct Point { x: Int, y: Int }

enum Shape {
    Circle(Int)
    Rect(Point, Point)
}

fn area(s: Shape) -> Int {
    return match s {
        Shape.Circle(r) => 3 * r * r,
        Shape.Rect(a, b) => (b.x - a.x) * (b.y - a.y),
    }
}

let shapes = [Shape.Circle(2), Shape.Rect(Point { x: 0, y: 0 }, Point { x: 3, y: 4 })]
var total = 0
for s in shapes { total += area(s) }
print("total area: {total}")

let ages = ["ada": 36, "linus": 21]
let age = ages["grace"] ?? 0 // map lookups return an optional
print("grace: {age}")

let big = shapes.map(fn(s: Shape) -> Int { return area(s) }).filter(fn(a: Int) -> Bool { return a > 11 })
print(big)
```

Output (identical on the VM and as a native executable):

```text
total area: 24
grace: 0
[12, 12]
```

What the checker guarantees for this program: every `match` is exhaustive, `ages["grace"]`
has type `Int?` and cannot be used as an `Int` without `??` or `if let`, `let` bindings
cannot be reassigned, and there is no implicit truthiness or Int/Float mixing. At run time,
Int arithmetic is overflow-checked and array indexing is bounds-checked; failures print a
stack trace and exit with status 1.

## What exists now

- **Language:** `let`/`var`, Int/Float/Bool/String, arrays, sorted maps, structs, enums with
  payloads, `impl` methods (including `var self` mutating methods), `match` with exhaustiveness
  checking, optionals (`T?`, `??`, `if let`, `while let`), closures, `const` with compile-time evaluation,
  string interpolation, `test` blocks, relative `import "file.kuro"`.
  Generics with trait bounds (`fn largest<T: Ord>(xs: [T]) -> T?`), user traits and
  conditional `impl ... where T: Bound`, compiled by monomorphization
  (see [docs/generics.md](docs/generics.md)). Values have copy-on-write
  value semantics; there is no garbage collector and no borrow checker: functions change a
  caller's value through `var` parameters (`fn grow(var xs: [Int])`, called as `grow(&xs)`),
  checked for exclusive access at compile time (see [docs/memory-model.md](docs/memory-model.md)).
  Errors are values: a built-in `Result<T, E>` plus a postfix `?` that propagates an `Err` (or a
  missing optional) to the caller, with no exceptions or unwinding
  (see [docs/error-handling.md](docs/error-handling.md)).
  Array helpers such as `fold`, `any`, `find`, `max_of`, `unique` and `chunks`, and string helpers
  (`pad_left`, `lines`, `words`, `is_blank`) come with every
  program, and your own function with the same name wins (see [docs/prelude.md](docs/prelude.md)).
- **Compiler:** lexer, recovering parser, type checker with local inference and lints, a
  verified bytecode format, and a native backend that emits C++17 and calls the system C++
  compiler (the approach Nim uses).
- **Tools:** `kuro new` (project scaffolding with `kuro.toml`), `kuro doc` (Markdown or HTML API
  docs from `///` comments), `kuro repl` (interactive loop on the VM), `kuro doctor` (toolchain and
  project health check), `kuro run`, `check`, `test`, `compile`, `build`, `emit-cpp`, `fmt`, `disasm`,
  and `kuro lsp`, a language server whose completion, hover and rename come from the type checker
  (see [docs/editors.md](docs/editors.md) and [docs/tools.md](docs/tools.md)).
- **Testing:** front-end unit tests, CLI integration tests, a conformance suite that runs every
  program on both backends and compares output, stderr and exit code, an ASan/UBSan CI job,
  and a test that type-checks every `kuro` code block in this repository's Markdown files
  (and compares the output where one is shown).

Not implemented yet (planned, see [docs/roadmap.md](docs/roadmap.md)): trait objects,
automatic error conversion, async and structured concurrency, FFI, reflection, a package manager,
a debugger, a WebAssembly backend and self-hosting.

## Build

Requirements: a C++17 compiler, CMake 3.16+, and Python 3 for the tests. `kuro build`
additionally needs a GCC- or Clang-compatible C++ compiler on `PATH` (or set `KURO_CXX`).

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Use

```sh
build/kuro new hello && cd hello           # kuro.toml, src/main.kuro with a test
kuro run && kuro test && kuro build        # with build/ on PATH; in a project the file is optional
```

```sh
build/kuro run examples/tour.kuro          # compile to bytecode and run on the VM
build/kuro check examples/tour.kuro        # type check only
build/kuro build examples/tour.kuro -o tour && ./tour   # native executable
build/kuro test file.kuro                  # run `test "name" { ... }` blocks
build/kuro fmt --check .                   # report files that need formatting
build/kuro repl                            # interactive session; :help lists commands
build/kuro doctor                          # check the C++ compiler, both backends and the project
build/kuro doc examples/tour.kuro --html   # HTML API docs with an index page in doc/
build/kuro compile examples/tour.kuro -o tour.kbc && build/kuro run tour.kbc
```

## Performance

Measured numbers (not estimates) against Python, Node.js and C are in
[benchmarks/README.md](benchmarks/README.md). In short: native KuroScript is close to C on
Float-heavy code and faster than Node.js on the five programs there; the bytecode VM is in
CPython's range, faster on some programs and slower on call-heavy ones.

## Documentation

[Language reference (draft)](docs/language-reference-draft.md) · [Language design](docs/language-design.md) · [Architecture](docs/architecture.md) · [Error handling](docs/error-handling.md) · [Built-ins](docs/builtins.md) ·
[Research notes](docs/research-notes.md) · [Roadmap](docs/roadmap.md) · [Status](STATUS.md)

Feature claims must be backed by implementation, tests and documentation. A large feature
list without conformance tests is not evidence of maturity.
