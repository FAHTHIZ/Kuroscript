# Kuro implementation status

This file is the honest record of what exists, what is in progress, and what is only planned.
A feature is listed as **done** only when it is implemented *and* covered by tests in CI.

## Done (implemented and tested)

| Component | Location | Tests |
|---|---|---|
| Diagnostics engine (file:line:col, caret rendering, help notes) | `src/support/diag.*` | `tests/unit/frontend_tests.cpp` |
| New lexer (Go-style automatic semicolons, string interpolation, hex/bin/oct, `///` doc comments) | `src/frontend/lexer.*` | front-end unit tests |
| New recovering recursive-descent parser (structs, enums, impl, match, closures, const, test blocks, imports) | `src/frontend/parser.*` | front-end unit tests |
| Static type checker with local inference, optionals (`T?`, `if let`, `while let`, `??`), immutable `let` / mutable `var`, `var self` mutating methods, closures with immutable captures, constant evaluation with overflow detection, recursive structs and enums (rejected only when no finite value exists), missing-return analysis | `src/sema/*` | front-end unit tests, `tests/conformance/while_let.kuro` (VM and native) |
| Exhaustiveness and unreachable-arm checking for `match` (Maranget usefulness algorithm) | `src/sema/checker.cpp` | front-end unit tests |
| Lints: unused variables, unreachable code, unused expression results | `src/sema/checker.cpp` | front-end unit tests |
| Bytecode v4 (reads v2–v4): instruction set including typed Int comparisons, fused local ops and `var` parameter slots; little-endian serializer with hostile-input count/string limits; structural verifier (operand ranges, jump targets, stack-height analysis, call arity); disassembler | `src/backend/bytecode.*` | `tests/test_cli.py` (round trip, corrupted file), `tests/fuzz_smoke.py` (truncated/mutated inputs) |
| Code generator from the typed AST (place paths for nested mutation, move-out/write-back for `var self` methods, closures with captured copies, `match` lowering) | `src/backend/codegen.*` | integration tests |
| VM: reference-counted values with copy-on-write, checked Int arithmetic, bounds checks, stack traces, recursion limit, re-entrant closure calls for `map`/`filter`, `test` block runner; frame/local and operand stack slots are properly constructed non-trivial C++ `Value` objects, with capacity checked before pointer arithmetic | `src/runtime/*` | integration tests, ASan/UBSan |
| Native backend: typed AST lowered to C++17 (typed temporaries preserve left-to-right evaluation; copy-on-write arrays/maps; shadow call stack for identical stack traces), compiled by the system C++ compiler; runtime headers embedded in `kuro` | `src/backend/cpp_emit.*`, `src/runtime/kuro_rt.hpp`, `src/driver/native.*` | `tests/run_conformance.py` |
| Backend conformance suite: golden stdout/stderr/exit code checked on the VM and on native executables, including mutation-sensitive compound-assignment evaluation order | `tests/conformance/` | CTest `backend_conformance` (`compound_place_order.kuro`) |
| AddressSanitizer + UBSan CI job; deterministic parser/bytecode fuzz-smoke suite with fixed seed and timeouts | `.github/workflows/ci.yml`, `tests/fuzz_smoke.py` | CI / CTest `fuzz_smoke` |
| `kuro` driver: `new`, `run`, `check`, `test`, `doc`, `compile`, `build`, `emit-cpp`, `fmt`, `repl`, `doctor`, `lsp`, `disasm`, `version`, `help`; relative `import "file.kuro"` | `src/driver/*` | integration tests |
| Formatter `kuro fmt` (`--check`, `--stdout`): token-based, keeps comments and line breaks, normalises indentation/spacing/blank lines/redundant `;`; refuses to write if re-lexing the output gives different tokens | `src/tools/format.*` | `tests/test_cli.py`; CI runs `kuro fmt --check` on the repo's `.kuro` files |
| Projects: `kuro new <dir>` scaffolds `kuro.toml` + `src/main.kuro` (with a test) + `.gitignore` + README; `run`/`check`/`test`/`build`/`doc` without a file use the nearest `kuro.toml`'s entry; builds and docs go to `target/`. Manifest is a strict TOML subset with line-numbered errors; `[dependencies]` is rejected until the package manager exists | `src/driver/project.*` | `tests/test_cli.py` |
| Documentation generator `kuro doc`: Markdown per source file from the checker's symbol table and `///` comments (signatures, fields, variants, methods, constant values; `_names` hidden) | `src/tools/docgen.*` | `tests/test_cli.py` |
| REPL `kuro repl`: expressions print their value, declarations and bindings persist, errors (type or runtime) discard only the failing entry, multi-line input while brackets are open, `:type`, `:load`, `:show`, `:reset`; replays recorded `input()`/`write_file()` results instead of repeating them | `src/tools/repl.*`, `ReplayLog` in `src/runtime/vm.*` | `tests/test_cli.py` |
| `kuro doctor`: platform, VM smoke test, C++ compiler discovery (`KURO_CXX`, `c++`, `g++`, `clang++`) with a native build-and-run smoke test, `kuro.toml` validity and entry type check; exit status 1 only for real problems | `src/driver/doctor.*` | `tests/test_cli.py` |
| `kuro doc --html`: self-contained HTML pages (light/dark styles, anchors matching the Markdown table of contents) plus `index.html` | `src/tools/docgen.*` | `tests/test_cli.py` |
| Generics and traits: generic functions, structs, enums and methods with inference from arguments and the expected type, or explicit type arguments at calls (`empty<Int>()`, `b.map<String>(f)`); definition-checked bodies (type parameters are opaque and need bounds); built-in traits `Eq`, `Ord`, `Num`, `Key`, `Show`; user traits with required/provided/static methods and `Self`; `impl Trait for Type` (also for `Int`/`Float`/`Bool`/`String`); conditional `impl ... where T: Bound`; monomorphized before lowering, so both backends see only concrete code. Design: [docs/generics.md](docs/generics.md) | `src/sema/checker.cpp`, `src/sema/types.*`, `src/frontend/parser.cpp`, `src/frontend/ast_clone.cpp` | `tests/conformance/generics.kuro`, `tests/conformance/explicit_type_args.kuro` (VM and native), front-end unit tests, `tests/test_cli.py`, `tests/test_lsp.py` |
| Ownership: mutable value semantics (no references, so no cycles; reference counting with copy-on-write frees everything deterministically); `var` parameters passed as `&place` with value-result semantics, so callees mutate the caller's value in place without copying; compile-time law of exclusivity (overlapping `&` arguments or receiver rejected; array elements at distinct constant indices are disjoint; exact types, mutable places only, no `var` functions as values). Bytecode v4 records `var` parameter slots (reads v2 and v3). Design: [docs/memory-model.md](docs/memory-model.md) | `src/sema/checker.cpp`, `src/backend/codegen.cpp`, `src/backend/cpp_emit.cpp`, `src/runtime/vm.cpp`, `src/backend/bytecode.*` | `tests/conformance/var_params.kuro`, `tests/conformance/var_params_const_index.kuro`, `tests/conformance/error_var_param_index.kuro` (VM and native), front-end unit tests, `tests/test_cli.py` |
| Error handling: built-in prelude (`src/prelude/prelude.kuro`, embedded in the compiler and checked with every program; dropped if the program declares its own `Result`) with generic `Result<T, E>` (`Ok`/`Err`) and methods `is_ok`, `is_err`, `ok`, `err`, `unwrap_or`, `map`, `map_err`, `and_then`, `unwrap`, `expect`; bare `Ok(x)`/`Err(e)` construction; postfix `?` on Results (same error type required) and optionals, lowered to a tag test and early return in both backends. The language server does not navigate into or rename prelude declarations; `kuro doc` skips them. Design: [docs/error-handling.md](docs/error-handling.md) | `src/prelude/`, `src/driver/pipeline.cpp`, `src/sema/checker.cpp`, `src/backend/codegen.cpp`, `src/backend/cpp_emit.cpp` | `tests/conformance/result.kuro`, `tests/conformance/error_unwrap.kuro` (VM and native), front-end unit tests, `tests/test_cli.py` |
| Array helpers in the prelude (`src/prelude/arrays.kuro`): generic `fold`, `any`, `all`, `find`, `position`, `count_if`, `min_of`, `max_of`, `flat_map`, `unique`, `chunks`, `zip_with`. A program's own function or constant with a prelude function's name replaces just that function. Design: [docs/prelude.md](docs/prelude.md) | `src/prelude/arrays.kuro`, `src/driver/pipeline.cpp` | `tests/conformance/prelude_arrays.kuro`, `tests/conformance/prelude_shadowing.kuro`, `tests/conformance/error_chunks.kuro` (VM and native), `tests/test_docs.py` |
| String helpers in the prelude (`src/prelude/strings.kuro`): `pad_left`, `pad_right`, `lines`, `words`, `is_blank`. Non-generic prelude functions are compiled into a program only when one of its files mentions their name. Design: [docs/prelude.md](docs/prelude.md) | `src/prelude/strings.kuro`, `src/driver/pipeline.cpp` | `tests/conformance/prelude_strings.kuro` (VM and native), `tests/test_docs.py` |
| Language server `kuro lsp` (LSP 3.17 over stdio, incremental sync): diagnostics, hover with types and `///` docs, go-to-definition, references, rename (+ prepareRename), completion from the checker's scopes (locals in scope, members of the receiver's real type, builtins, auto-import of declarations in sibling files), signature help, document symbols, formatting, quick fixes (rename unused to `_x`, `let`→`var`, add import, did-you-mean); reanalyzes open importers when dependency overlays change or close | `src/tools/lsp.*`, `src/support/json.*` | CTest `language_server` (`tests/test_lsp.py`, also run under ASan) |
| Recursive structs and enums (`Add(Expr, Expr)`, `next: Node?`, mutual recursion, generic `List<T>`): value semantics preserved; the native backend stores recursive fields and payloads in a copy-on-write `kr::Box` chosen automatically, the VM's values are already shared; types with no finite value are rejected | `src/sema/checker.cpp`, `src/backend/cpp_emit.cpp`, `src/runtime/kuro_rt.hpp` | `tests/conformance/recursive_types.kuro` (VM and native), front-end unit tests, `tests/test_docs.py` |
| Blocks as values: `if`/`else` expressions (with `else if` chains), `match` arms whose blocks yield their last expression, trailing `if`/`else` statements as a block's value, diverging branches (`return`, `continue`, `panic`) that fit any type, `null` + `T` branches giving `T?` | `src/frontend/parser.cpp`, `src/sema/checker.cpp`, `src/backend/codegen.cpp`, `src/backend/cpp_emit.cpp` | `tests/conformance/if_expressions.kuro` (VM and native), front-end unit tests, `tests/test_docs.py` |
| Generic inference for unit variants: bare variants of generic enums (`Tree.Leaf`) take their type arguments from the other arguments or the expected result type, so `Tree.Branch(Tree.Leaf, x, Tree.Leaf)` needs no annotations | `src/sema/checker.cpp` | `tests/conformance/generics.kuro` (VM and native), front-end unit tests |
| Bitwise operators on `Int`: `&`, `\|`, `^`, `~`, `<<`, `>>` and `&=`, `\|=`, `^=`, `<<=`, `>>=`, binding tighter than comparisons; `<<` never overflows, `>>` is arithmetic, shift amounts outside 0..63 are runtime errors (compile-time in constants); bytecode v5 adds the opcodes | `src/frontend/`, `src/sema/checker.cpp`, `src/backend/`, `src/runtime/`, `src/tools/format.cpp` | `tests/conformance/bitwise.kuro`, `tests/conformance/error_shift.kuro` (VM and native), front-end unit tests, `tests/test_docs.py` |
| Or-patterns `A(x) \| B(x) => x` (any depth; alternatives bind the same names and types, sharing slots) and Int range patterns `1..=5`, `0..10`, both counted by the exhaustiveness and reachability checks. User types named like prelude type parameters (`E`, `T`) no longer break `Result` | `src/frontend/parser.cpp`, `src/sema/checker.cpp`, `src/backend/codegen.cpp`, `src/backend/cpp_emit.cpp`, `src/driver/pipeline.cpp` | `tests/conformance/or_range_patterns.kuro` (VM and native), front-end unit tests, `tests/test_docs.py` |
| Tuples: types `(Int, String)`, literals `(a, b)`, element access `t.0`, equality, destructuring in `let`/`var`/`for`, tuple patterns in `match` (counted by exhaustiveness), and prelude `enumerate`, `zip`, `entries` | `src/frontend/parser.cpp`, `src/sema/checker.cpp`, `src/backend/codegen.cpp`, `src/backend/cpp_emit.cpp`, `src/prelude/arrays.kuro` | `tests/conformance/tuples.kuro` (VM and native), front-end unit tests, `tests/test_docs.py` |

## In progress

- Tooling: a workspace index for the language server, a debug adapter.

## Planned (not implemented yet)

Trait objects (`dyn`), supertraits, operator overloading, async/await, structured concurrency, FFI, reflection, package manager and registry,
debugger, WASM backend, self-hosting. See `docs/roadmap.md`.

## Known limitations

- `kuro build` needs a GCC- or Clang-compatible C++17 compiler on `PATH` (or `KURO_CXX`); MSVC `cl.exe` command lines are not supported yet.
- Language server: while a file has parse errors, semantic features use the last version of it that parsed; references and rename only see files in the edited file's import closure (there is no workspace index yet).
- Generics: no explicit type arguments on enum constructors, generic functions cannot be used as values, no
  trait objects, supertraits, associated types or generic trait methods; `or`/`and` are keywords
  and cannot be method names. Methods added to primitive types by trait impls are not listed in
  `kuro doc` output. Monomorphization duplicates code per instance (see `docs/generics.md`).
- Ownership: elements of one array count as overlapping unless both indices are distinct
  compile-time constants, so `swap(&xs[0], &xs[1])` is accepted but `swap(&xs[i], &xs[j])` is
  rejected; there are no consuming (`sink`) parameters or last-use moves yet, so
  `ys = f(ys)` still copies `ys` once per call. Reference counts are non-atomic.
- Error handling: `?` requires identical error types (no implicit `From`-style conversion; use
  `map_err`); built-in I/O functions still return optionals rather than `Result`s with a reason.
- Native enums store every variant's payload side by side (no union), trading memory for simplicity.

- Deeply nested values are destroyed and printed recursively; extremely deep structures can exhaust the native stack.
- The typed AST is the only IR; there is no separate optimizing mid-level IR yet.
- `.kbc` v1 files from the prototype are not readable by this toolchain. The current v4 loader accepts v2, v3 and v4 files; bytecode is not yet promised as a stable long-term distribution ABI.
- The formatter keeps the author's line breaks; it does not re-wrap long lines.
- The REPL re-checks and re-runs the whole session for every entry (on a fresh VM), so each entry
  costs as much as everything before it, and top-level names cannot be redeclared within a session.
  Output of earlier entries is assumed to be deterministic: a prefix that prints `clock()` values can
  make the REPL show a few characters of old output again. Runtime stack traces use line numbers of
  the whole session, not of the entry.
