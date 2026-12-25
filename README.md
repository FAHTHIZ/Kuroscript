# Kuro

**Write it like a script. Ship it like C.**

Kuro is a statically typed, general-purpose programming language. The same program runs
instantly on a verified bytecode VM while you iterate, and compiles to a native executable
when you ship. No garbage collector, no borrow checker, no `null`, no exceptions, no
implicit conversions: just values, types and a compiler that tells you what is wrong
before the program runs.

```kuro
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

Output:

```text
total area: 24
grace: 0
[12, 12]
```

The output is identical on the VM (`kuro run`) and as a native binary (`kuro build`); CI
checks that for every conformance program, including stderr and exit codes.

## Why Kuro

| | |
|---|---|
| **Safe by default** | Exhaustive `match`, optionals instead of `null`, `let` is immutable, no implicit truthiness or Int/Float mixing. Int arithmetic is overflow-checked and indexing is bounds-checked, with a stack trace on failure. |
| **Fast when it counts** | Native code is within reach of C on numeric work and beat Node.js on all five [benchmarks](benchmarks/README.md). |
| **Simple memory model** | Mutable value semantics: copy-on-write values, deterministic reference counting, no cycles, no GC pauses, no lifetimes. Functions mutate a caller's value only through explicit `var` parameters (`grow(&xs)`), checked for exclusive access at compile time. |
| **Errors are values** | A built-in `Result<T, E>` and a postfix `?` that propagates failure. No exceptions, no unwinding, no hidden control flow. |
| **Expressive data** | Structs, enums with payloads, tuples, recursive types, and patterns that destructure all of them: `Rect(Point { x, .. }, _) \| Dot(x) if x > 0 => ...`, with `if`/`match` as expressions. |
| **Real generics** | Generic functions and types with trait bounds, user traits and supertraits, conditional `impl ... where T: Bound`, operator overloading through traits (`impl Add for Vec2`), compiled by monomorphization. |
| **One tool** | `kuro` runs, tests, builds, formats, documents, checks your toolchain and serves the language server. |

## A closer look

```kuro
trait Describe {
    fn describe(self) -> String
}

struct Account { owner: String, balance: Int }

impl Describe for Account {
    fn describe(self) -> String { return "{self.owner}: {self.balance}" }
}

fn withdraw(var acc: Account, amount: Int) -> Result<Int, String> {
    if amount > acc.balance { return Err("insufficient funds") }
    acc.balance -= amount
    return Ok(acc.balance)
}

fn pay_twice(var acc: Account, amount: Int) -> Result<Int, String> {
    let _ = withdraw(&acc, amount)?
    return withdraw(&acc, amount)
}

var acc = Account { owner: "ada", balance: 100 }
print(pay_twice(&acc, 30).unwrap_or(-1))
print(pay_twice(&acc, 30).unwrap_or(-1))
print(acc.describe())

test "withdraw refuses overdrafts" {
    var a = Account { owner: "x", balance: 5 }
    assert(withdraw(&a, 10).is_err())
}
```

Output:

```text
40
-1
ada: 10
```

## Get started

Requirements: a C++17 compiler, CMake 3.16+, Python 3 (for the tests). `kuro build` also needs
a GCC- or Clang-compatible C++ compiler on `PATH` (or set `KURO_CXX`).

```sh
git clone https://github.com/FenXtD/kuro.git && cd kuro
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Create and run a project:

```sh
build/kuro new hello && cd hello   # kuro.toml + src/main.kuro with a test
kuro run                           # run on the VM (with build/ on PATH)
kuro test                          # run `test "..." { }` blocks
kuro build                         # native executable in target/
```

## The `kuro` command

| Command | What it does |
|---|---|
| `kuro run file.kuro` | Type-check, compile to bytecode, run on the VM |
| `kuro build file.kuro -o app` | Compile to a native executable |
| `kuro check file.kuro` | Type-check only |
| `kuro test file.kuro` | Run `test` blocks |
| `kuro fmt [--check] .` | Format source files |
| `kuro doc file.kuro [--html]` | API docs from `///` comments |
| `kuro repl` | Interactive session (`:help` for commands) |
| `kuro lsp` | Language server: diagnostics, hover, completion, rename, inlay hints, quick fixes |
| `kuro doctor` | Check the C++ compiler, both backends and the project |
| `kuro new <dir>` | Scaffold a project |
| `kuro compile` / `disasm` / `emit-cpp` | Write `.kbc` bytecode, disassemble it, or show generated C++ |

Editor setup: [docs/editors.md](docs/editors.md). All tools: [docs/tools.md](docs/tools.md).

## Performance

Median wall-clock seconds, including start-up ([full results and method](benchmarks/README.md)):

| Benchmark | Kuro native | C -O2 | Node.js | Python | Kuro VM |
|---|---:|---:|---:|---:|---:|
| fib | 0.010 | 0.002 | 0.080 | 0.094 | 0.139 |
| sieve | 0.093 | 0.020 | 0.178 | 1.339 | 1.693 |
| mandel | 0.028 | 0.029 | 0.104 | 1.913 | 0.910 |
| sort | 0.097 | 0.142 | 0.445 | 0.685 | 0.191 |
| wordfreq | 0.076 | n/a | 0.096 | 0.406 | 0.192 |

Five micro-benchmarks on one machine are not a general claim; they are reproducible with
`python3 benchmarks/run.py build/kuro`.

## How it works

```text
source ─▶ lexer ─▶ parser ─▶ type checker ─▶ monomorphizer ─┬─▶ bytecode ─▶ verifier ─▶ VM
                                                             └─▶ C++17 ─▶ system compiler ─▶ executable
```

One front end, two backends that must agree byte for byte. The bytecode format is verified
before it runs (operand ranges, jump targets, stack heights, call arity), so a corrupted or
hostile `.kbc` file is rejected instead of executed. Details: [docs/architecture.md](docs/architecture.md).

## Status

Kuro is `0.2.0-dev`: the core language, both backends and the tools work and are tested on
Linux, macOS and Windows in CI, with an AddressSanitizer/UBSan job and a fuzz-smoke suite.
It is not yet stable: syntax may change, and there is no package manager or standard library
beyond the built-in prelude yet. [STATUS.md](STATUS.md) lists exactly what is done and
tested; [docs/roadmap.md](docs/roadmap.md) lists what comes next (trait objects, `Result`-returning I/O, a standard library, packages, concurrency,
WebAssembly).

A feature is listed as done only when it is implemented, tested on both backends and
documented.

## Documentation

- [Language reference (draft)](docs/language-reference-draft.md)
- [Language design](docs/language-design.md) and [research notes](docs/research-notes.md)
- [Generics and traits](docs/generics.md)
- [Memory model](docs/memory-model.md)
- [Error handling](docs/error-handling.md)
- [Built-ins](docs/builtins.md) and [prelude](docs/prelude.md)
- [Architecture](docs/architecture.md)
- [Tools](docs/tools.md) and [editors](docs/editors.md)
- [Roadmap](docs/roadmap.md) and [status](STATUS.md)
