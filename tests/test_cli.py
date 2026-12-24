#!/usr/bin/env python3
"""Black-box tests for the KuroScript command-line tool."""
from __future__ import annotations

import os
import pathlib
import shutil
import subprocess
import sys
import tempfile


BINARY = pathlib.Path(sys.argv[1]).resolve()
ROOT = pathlib.Path(__file__).resolve().parents[1]


def run(*args: str) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        [str(BINARY), *map(str, args)],
        text=True,
        capture_output=True,
        check=False,
    )


def run_in(cwd: pathlib.Path, *args: str) -> subprocess.CompletedProcess[str]:
    return subprocess.run([str(BINARY), *map(str, args)], text=True, capture_output=True, check=False, cwd=cwd)


def run_stdin(stdin: str, *args: str, cwd: pathlib.Path | None = None) -> subprocess.CompletedProcess[str]:
    return subprocess.run([str(BINARY), *map(str, args)], input=stdin, text=True, capture_output=True, check=False, cwd=cwd)


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def main() -> int:
    hello = run("run", str(ROOT / "examples" / "hello.kuro"))
    require(hello.returncode == 0, f"hello program failed: {hello.stderr}")
    require(
        hello.stdout.splitlines() == [
            "Hello from KuroScript!",
            "36",
            "The condition is true.",
            "0",
            "1",
            "2",
            "10",
        ],
        f"unexpected hello output: {hello.stdout!r}",
    )

    flow = run("run", str(ROOT / "examples" / "control_flow.kuro"))
    require(flow.returncode == 0, f"control-flow program failed: {flow.stderr}")
    require(flow.stdout.splitlines() == ["The sum from 1 to 10 is 55.", "55"], "control-flow output mismatch")

    short_circuit = run("run", str(ROOT / "examples" / "short_circuit.kuro"))
    require(short_circuit.returncode == 0, f"short-circuit evaluation failed: {short_circuit.stderr}")
    require(short_circuit.stdout.splitlines() == ["false", "true"], "logical operators did not short-circuit")

    with tempfile.TemporaryDirectory(prefix="kuro-test-") as directory:
        bytecode = pathlib.Path(directory) / "hello.kbc"
        compiled = run("compile", str(ROOT / "examples" / "hello.kuro"), "-o", str(bytecode))
        require(compiled.returncode == 0, f"bytecode compilation failed: {compiled.stderr}")
        require(bytecode.is_file() and bytecode.stat().st_size > 9, "bytecode file was not created")
        executed = run("run", str(bytecode))
        require(executed.returncode == 0, f"bytecode execution failed: {executed.stderr}")
        require(executed.stdout == hello.stdout, "source and bytecode execution differ")
        inspected = run("disasm", str(bytecode))
        require(inspected.returncode == 0 and "CallBuiltin" in inspected.stdout, "bytecode disassembly failed")

        corrupted = pathlib.Path(directory) / "corrupted.kbc"
        corrupted.write_bytes(b"not-a-kuro-bytecode-file")
        rejected = run("run", str(corrupted))
        require(
            rejected.returncode != 0 and "not a KuroScript bytecode file" in rejected.stderr,
            "malformed bytecode was not rejected",
        )

    with tempfile.TemporaryDirectory(prefix="kuro-invalid-") as directory:
        source = pathlib.Path(directory) / "invalid.kuro"
        source.write_text("let value = 10 / 0;\nprint(value);\n", encoding="utf-8")
        failure = run("run", str(source))
        require(failure.returncode != 0, "division by zero unexpectedly succeeded")
        require("division by zero" in failure.stderr, f"missing useful runtime diagnostic: {failure.stderr}")

        source.write_text("print(1 + true);\n", encoding="utf-8")
        type_failure = run("run", str(source))
        require(
            type_failure.returncode != 0 and "operator '+' cannot be applied to Int and Bool" in type_failure.stderr,
            "invalid operand types were not rejected",
        )

        source.write_text("let value = ;\n", encoding="utf-8")
        syntax = run("check", str(source))
        require(syntax.returncode != 0 and "parser error" in syntax.stderr, "syntax error was not diagnosed")

        source.write_text("print(9223372036854775808)\n", encoding="utf-8")
        oversized = run("check", str(source))
        require(
            oversized.returncode != 0 and "requires a leading '-'" in oversized.stderr,
            f"positive 2^63 literal was not rejected clearly: {oversized.stderr}",
        )

        source.write_text("print(-9223372036854775809)\n", encoding="utf-8")
        beyond_min = run("check", str(source))
        require(
            beyond_min.returncode != 0 and "does not fit in Int" in beyond_min.stderr,
            f"integer below Int minimum was not rejected: {beyond_min.stderr}",
        )

    # Formatter: normalises layout, keeps comments, is idempotent, and --check reports.
    with tempfile.TemporaryDirectory() as fmt_dir:
        messy = pathlib.Path(fmt_dir) / "messy.kuro"
        messy.write_text(
            "// keep me\n\n\nfn  add( a:Int,b:Int )->Int{\nreturn a+b   // trailing\n}\n"
            "var xs=[1,2,3];\nfor x in xs{print(add(x,-1))}\n",
            encoding="utf-8",
        )
        expected = (
            "// keep me\n\nfn add(a: Int, b: Int) -> Int {\n    return a + b // trailing\n}\n"
            "var xs = [1, 2, 3]\nfor x in xs { print(add(x, -1)) }\n"
        )
        before = run("run", str(messy))
        check = run("fmt", "--check", fmt_dir)
        require(check.returncode == 1 and "messy.kuro" in check.stdout, f"fmt --check did not flag the file: {check.stdout!r}")
        formatted = run("fmt", str(messy))
        require(formatted.returncode == 0, f"fmt failed: {formatted.stderr}")
        require(messy.read_text(encoding="utf-8") == expected, f"unexpected fmt output: {messy.read_text(encoding='utf-8')!r}")
        require(run("fmt", "--check", fmt_dir).returncode == 0, "fmt is not idempotent")
        after = run("run", str(messy))
        require(before.stdout == after.stdout == "0\n1\n2\n", "formatting changed program behaviour")
        broken = pathlib.Path(fmt_dir) / "broken.kuro"
        broken.write_text('print("unterminated)\n', encoding="utf-8")
        bad = run("fmt", str(broken))
        require(bad.returncode == 1 and broken.read_text(encoding="utf-8") == 'print("unterminated)\n', "fmt touched a file with lex errors")

    with tempfile.TemporaryDirectory() as proj_dir:
        root = pathlib.Path(proj_dir)
        created = run_in(root, "new", "demo")
        require(created.returncode == 0, f"kuro new failed: {created.stderr}")
        demo = root / "demo"
        for rel in ("kuro.toml", "src/main.kuro", ".gitignore", "README.md"):
            require((demo / rel).is_file(), f"kuro new did not create {rel}")
        require(run_in(root, "new", "demo").returncode == 1, "kuro new overwrote an existing project")
        require(run_in(root, "new", "Bad").returncode == 1, "kuro new accepted an invalid package name")
        r = run_in(demo / "src", "run")
        require(r.returncode == 0 and r.stdout == "Hello, world!\n", f"project run failed: {r.stdout!r} {r.stderr}")
        t = run_in(demo, "test")
        require(t.returncode == 0 and "1 passed, 0 failed" in t.stdout, f"project test failed: {t.stdout} {t.stderr}")
        require(run_in(demo, "check").returncode == 0, "project check failed")
        (demo / "src" / "main.kuro").write_text(
            "/// Adds.\nfn add(a: Int, b: Int) -> Int { return a + b }\n"
            "/// A pair.\nstruct Pair {\n    /// First.\n    a: Int,\n    b: Int,\n}\n"
            "impl Pair {\n    /// Sum.\n    fn sum(self) -> Int { return self.a + self.b }\n}\n"
            "const LIMIT = 3\nfn _private() {}\nprint(add(1, 2))\n",
            encoding="utf-8",
        )
        d = run_in(demo, "doc")
        page = demo / "target" / "doc" / "main.md"
        require(d.returncode == 0 and page.is_file(), f"kuro doc failed: {d.stdout} {d.stderr}")
        md = page.read_text(encoding="utf-8")
        for needle in ("fn add(a: Int, b: Int) -> Int", "Adds.", "struct Pair", "- `a: Int` — First.",
                       "#### Pair.sum", "Sum.", "const LIMIT: Int = 3"):
            require(needle in md, f"kuro doc output lacks {needle!r}:\n{md}")
        require("_private" not in md, "kuro doc documented a private declaration")
        h = run_in(demo, "doc", "--html", "-o", "target/html")
        html_dir = demo / "target" / "html"
        require(h.returncode == 0 and (html_dir / "main.html").is_file() and (html_dir / "index.html").is_file(),
                f"kuro doc --html failed: {h.stdout} {h.stderr}")
        html = (html_dir / "main.html").read_text(encoding="utf-8")
        for needle in ('<h3 id="add">add</h3>', "fn add(a: Int, b: Int) -&gt; Int", '<a href="#pair"><code>Pair</code></a>',
                       "<li><code>a: Int</code> — First.</li>", '<a href="index.html">Index</a>'):
            require(needle in html, f"kuro doc --html output lacks {needle!r}:\n{html}")
        require('href="main.html"' in (html_dir / "index.html").read_text(encoding="utf-8"), "HTML index does not link the page")
        doctor = run_in(demo, "doctor")
        require("ok    bytecode VM" in doctor.stdout and "ok    project demo" in doctor.stdout and "type checks" in doctor.stdout,
                f"kuro doctor output unexpected: {doctor.stdout} {doctor.stderr}")
        require(doctor.returncode == (1 if "FAIL" in doctor.stdout else 0), "kuro doctor exit status does not match its report")
        if not os.environ.get("KURO_SKIP_NATIVE") and (os.environ.get("KURO_CXX") or any(shutil.which(c) for c in ("c++", "g++", "clang++"))):
            b = run_in(demo, "build")
            exe = demo / "target" / ("demo.exe" if os.name == "nt" else "demo")
            require(b.returncode == 0 and exe.is_file(), f"project build failed: {b.stdout} {b.stderr}")
        (demo / "kuro.toml").write_text('[package]\nname = "demo"\n[dependencies]\nfoo = "1.0"\n', encoding="utf-8")
        bad = run_in(demo, "run")
        require(bad.returncode == 1 and "line 4" in bad.stderr and "not supported" in bad.stderr,
                f"manifest error not reported: {bad.stderr}")
        require(run_in(root, "run").returncode == 1, "run without a file or project should fail")

    # The REPL: values of expressions are printed, declarations persist, errors do not end the
    # session, earlier output and input() prompts are not repeated, and exit() ends it.
    session = run_stdin(
        "let x = 40\n"
        "x + 2\n"
        "fn sq(n: Int) -> Int {\n    return n * n\n}\n"
        "sq(3)\n"
        "print(\"side effect\")\n"
        "let name = input() ?? \"nobody\"\n"
        "ada\n"
        "\"hi {name}\"\n"
        "undefined_name\n"
        "[1, 2][9]\n"
        "let x = 1\n"
        ":type sq\n"
        ":type [x]\n"
        "var xs = [3, 1]\n"
        "xs.push(2)\n"
        "xs\n"
        "xs.len()\n"
        "exit(4)\n"
        "print(\"unreachable\")\n",
        "repl",
    )
    require(session.returncode == 4, f"repl exit code: {session.returncode} {session.stderr}")
    require(session.stdout.splitlines() == ["42", "9", "side effect", "hi ada", "fn(Int) -> Int", "[Int]", "[3, 1, 2]", "3"],
            f"unexpected repl output: {session.stdout!r} {session.stderr}")
    require("unknown name 'undefined_name'" in session.stderr and "<repl>:1:1" in session.stderr,
            f"repl did not report the type error relative to the entry: {session.stderr}")
    require("out of bounds" in session.stderr, f"repl did not report the runtime error: {session.stderr}")
    require("already declared" in session.stderr and ":reset" in session.stderr, f"repl redeclaration note missing: {session.stderr}")
    with tempfile.TemporaryDirectory() as repl_dir:
        lib = pathlib.Path(repl_dir) / "lib.kuro"
        lib.write_text("fn twice(n: Int) -> Int { return 2 * n }\n", encoding="utf-8")
        loaded = run_stdin(":load lib.kuro\ntwice(21)\n:reset\ntwice(1)\n:bogus\n", "repl", cwd=pathlib.Path(repl_dir))
        require(loaded.returncode == 0 and loaded.stdout.splitlines() == ["loaded lib.kuro", "42", "cleared"],
                f"repl :load/:reset failed: {loaded.stdout!r} {loaded.stderr}")
        require("unknown name 'twice'" in loaded.stderr and "unknown command ':bogus'" in loaded.stderr,
                f"repl :reset did not forget declarations: {loaded.stderr}")

    # Generics and traits: definition-checked bodies and precise diagnostics.
    generic_errors = [
        ("fn f<T>(x: T) -> T {\n    return x + x\n}\nfn main() {\n}\n", "add a bound: T: Num"),
        ("fn f<T: Ord>(x: T) -> T {\n    return x\n}\nfn main() {\n    let g = fn(a: Int) => a\n    f(g)\n}\n",
         "'f' requires T: Ord, but fn(Int) -> Int does not implement 'Ord'"),
        ("fn f<T>() -> [T] {\n    return []\n}\nfn main() {\n    f()\n}\n", "cannot infer type parameter 'T' of 'f'"),
        ("trait A {\n    fn a(self) -> Int\n}\nstruct S {\n    x: Int\n}\nimpl A for S {\n}\nfn main() {\n}\n",
         "'S' does not implement 'a', required by trait 'A'"),
        ("trait A {\n    fn a(self) -> Int\n}\nstruct S {\n    x: Int\n}\nimpl A for S {\n    fn a(self) -> String {\n        return \"\"\n    }\n}\nfn main() {\n}\n",
         "method 'a' does not match its declaration in trait 'A'"),
        ("fn f<T>(x: T) -> Int {\n    return f([x])\n}\nfn main() {\n    print(f(1))\n}\n", "generic instantiation is too deep"),
        ("fn f<T>(x: T) -> T {\n    return x\n}\nfn main() {\n    let g = f\n    print(g(1))\n}\n", "cannot be used as a value yet"),
        ("trait A {\n    fn a(self) -> Int\n}\nfn f<T>(x: T) -> Int {\n    return x.a()\n}\nfn main() {\n}\n", "add a bound: T: A"),
        ("enum M<T> {\n    J(T)\n    N\n}\nfn main() {\n    let m = M.N\n    print(m)\n}\n", "cannot infer the type arguments of 'M.N'"),
        ("impl Eq for Int {\n}\nfn main() {\n}\n", "'Eq' is a built-in trait"),
        ("struct B<T> {\n    v: T\n}\nfn main() {\n    let b: B<Int, Int> = B { v: 1 }\n    print(b)\n}\n", "expects 1 type argument, found 2"),
        ("struct P {\n    x: Int\n}\nimpl P {\n    fn or(self) {\n    }\n}\nfn main() {\n}\n", "expected a function name"),
    ]
    var_param_errors = [
        ("fn bump(var n: Int) {\n    n += 1\n}\nfn two(var a: Int, var b: Int) {\n}\nfn opt(var x: Int?) {\n}\nstruct P {\n    x: Int\n    y: Int\n}\nfn main() {\n    var n = 1\n    bump(n)\n}\n", "must be a place written with '&'"),
        ("fn bump(var n: Int) {\n    n += 1\n}\nfn two(var a: Int, var b: Int) {\n}\nfn opt(var x: Int?) {\n}\nstruct P {\n    x: Int\n    y: Int\n}\nfn main() {\n    let n = 1\n    bump(&n)\n}\n", "declared with 'let'"),
        ("fn bump(var n: Int) {\n    n += 1\n}\nfn two(var a: Int, var b: Int) {\n}\nfn opt(var x: Int?) {\n}\nstruct P {\n    x: Int\n    y: Int\n}\nfn main() {\n    var n = 1\n    two(&n, &n)\n}\n", "overlapping mutable accesses"),
        ("fn bump(var n: Int) {\n    n += 1\n}\nfn two(var a: Int, var b: Int) {\n}\nfn opt(var x: Int?) {\n}\nstruct P {\n    x: Int\n    y: Int\n}\nfn main() {\n    var xs = [1, 2]\n    var i = 0\n    two(&xs[i], &xs[1])\n}\n", "overlapping mutable accesses"),
        ("fn bump(var n: Int) {\n    n += 1\n}\nfn two(var a: Int, var b: Int) {\n}\nfn opt(var x: Int?) {\n}\nstruct P {\n    x: Int\n    y: Int\n}\nfn main() {\n    var xs = [1, 2]\n    two(&xs[1], &xs[1])\n}\n", "overlapping mutable accesses"),
        ("fn bump(var n: Int) {\n    n += 1\n}\nfn two(var a: Int, var b: Int) {\n}\nfn opt(var x: Int?) {\n}\nstruct P {\n    x: Int\n    y: Int\n}\nfn main() {\n    var n = 1\n    print(&n)\n}\n", "this parameter is not 'var'"),
        ("fn bump(var n: Int) {\n    n += 1\n}\nfn two(var a: Int, var b: Int) {\n}\nfn opt(var x: Int?) {\n}\nstruct P {\n    x: Int\n    y: Int\n}\nfn main() {\n    var n = 1\n    opt(&n)\n}\n", "has type Int?, but this place has type Int"),
        ("fn bump(var n: Int) {\n    n += 1\n}\nfn two(var a: Int, var b: Int) {\n}\nfn opt(var x: Int?) {\n}\nstruct P {\n    x: Int\n    y: Int\n}\nfn main() {\n    let f = bump\n    print(1)\n}\n", "cannot be used as a value"),
        ("fn bump(var n: Int) {\n    n += 1\n}\nfn two(var a: Int, var b: Int) {\n}\nfn opt(var x: Int?) {\n}\nstruct P {\n    x: Int\n    y: Int\n}\nfn main() {\n    let f = fn(var x: Int) => x\n}\n", "closure parameters cannot be 'var'"),
        ("fn bump(var n: Int) {\n    n += 1\n}\nfn two(var a: Int, var b: Int) {\n}\nfn opt(var x: Int?) {\n}\nstruct P {\n    x: Int\n    y: Int\n}\nfn main() {\n    var n = 1\n    let f = fn() => bump(&n)\n    f()\n}\n", "cannot modify captured variable 'n'"),
        ("fn bump(var n: Int) {\n    n += 1\n}\nfn two(var a: Int, var b: Int) {\n}\nfn opt(var x: Int?) {\n}\nstruct P {\n    x: Int\n    y: Int\n}\nfn main() {\n    var m = [\"a\": 1]\n    bump(&m[\"a\"])\n}\n", "map entries cannot be modified in place"),
        ("fn bump(var n: Int) {\n    n += 1\n}\nfn two(var a: Int, var b: Int) {\n}\nfn opt(var x: Int?) {\n}\nstruct P {\n    x: Int\n    y: Int\n}\nfn main() {\n    var p = P { x: 1, y: 2 }\n    two(&p.x, &p.y)\n    two(&p.x, &p.x)\n}\n", "overlapping mutable accesses"),
    ]
    with tempfile.TemporaryDirectory(prefix="kuro-var-params-") as directory:
        source = pathlib.Path(directory) / "var_params.kuro"
        for text, message in var_param_errors:
            source.write_text(text, encoding="utf-8")
            result = subprocess.run([str(BINARY), "check", str(source)], capture_output=True, text=True, timeout=10, check=False)
            require(result.returncode != 0 and message in result.stderr,
                    f"expected diagnostic {message!r}, got: {result.stderr}")
        # the `?` operator (docs/error-handling.md)
        pre = "fn f() -> Result<Int, String> {\n    return Ok(1)\n}\nfn o() -> Int? {\n    return 1\n}\n"
        try_errors = [
            (pre + "let x = f()?\nprint(x)\n", "cannot be used at the top level of a script"),
            (pre + "fn g() -> Result<Int, Int> {\n    return Ok(f()?)\n}\n", "cannot propagate an error of type String"),
            (pre + "fn g() -> Int {\n    return f()?\n}\n", "requires the enclosing function to return a Result"),
            (pre + "fn g() -> Int {\n    return o()?\n}\n", "requires the enclosing function to return an optional"),
            (pre + "let h = fn() {\n    return o()?\n}\nprint(h())\n", "needs the closure's return type to be declared"),
            (pre + "fn g() -> Int? {\n    let x = 3\n    return x?\n}\n", "requires a Result or an optional value, found Int"),
            (pre + "let r = Ok(3)\nprint(r)\n", "cannot infer type parameter 'E'"),
        ]
        for text, message in try_errors:
            source.write_text(text, encoding="utf-8")
            result = subprocess.run([str(BINARY), "check", str(source)], capture_output=True, text=True, timeout=10, check=False)
            require(result.returncode != 0 and message in result.stderr,
                    f"expected diagnostic {message!r}, got: {result.stderr}")
        # a program's own `Result` replaces the prelude's
        source.write_text("struct Result {\n    v: Int\n}\nprint(Result { v: 2 }.v)\n", encoding="utf-8")
        result = subprocess.run([str(BINARY), "run", str(source)], capture_output=True, text=True, timeout=10, check=False)
        require(result.returncode == 0 and result.stdout == "2\n", f"user Result: {result.stdout}{result.stderr}")
        # a parse error inside a `while` condition must not disable struct literals afterwards
        source.write_text("struct P {\n    x: Int\n}\nfn main() {\n    while var a = 1 {\n    }\n    let p = P { x: 1 }\n    print(p)\n}\n", encoding="utf-8")
        result = subprocess.run([str(BINARY), "check", str(source)], capture_output=True, text=True, timeout=10, check=False)
        require("1 error found" in result.stderr and "parser error" in result.stderr, f"parser recovery: {result.stderr}")
        # `while let` bindings take part in the unused-variable lint
        source.write_text("fn main() {\n    var xs = [1]\n    while let x = xs.pop() {\n    }\n    var ys = [2]\n    while let _y = ys.pop() {\n    }\n}\n", encoding="utf-8")
        result = subprocess.run([str(BINARY), "check", str(source)], capture_output=True, text=True, timeout=10, check=False)
        require(result.returncode == 0 and "unused variable 'x'" in result.stderr and "'_y'" not in result.stderr,
                f"while let lint: {result.stderr}")
        # disjoint fields of one struct may be passed together
        source.write_text("fn bump(var n: Int) {\n    n += 1\n}\nfn two(var a: Int, var b: Int) {\n}\nfn opt(var x: Int?) {\n}\nstruct P {\n    x: Int\n    y: Int\n}\nfn main() {\n    var p = P { x: 1, y: 1 }\n    two(&p.x, &p.y)\n    bump(&p.x)\n    print(p)\n}\n", encoding="utf-8")
        result = subprocess.run([str(BINARY), "run", str(source)], capture_output=True, text=True, timeout=10, check=False)
        require(result.returncode == 0 and result.stdout == "P { x: 2, y: 1 }\n", f"disjoint var arguments: {result.stdout}{result.stderr}")

    with tempfile.TemporaryDirectory(prefix="kuro-generics-") as directory:
        source = pathlib.Path(directory) / "generic.kuro"
        for text, message in generic_errors:
            source.write_text(text, encoding="utf-8")
            result = subprocess.run([str(BINARY), "check", str(source)], capture_output=True, text=True, timeout=10, check=False)
            require(result.returncode != 0 and message in result.stderr,
                    f"expected diagnostic {message!r}, got: {result.stderr}")

    version = run("version")
    require(version.returncode == 0 and "KuroScript" in version.stdout, "version command failed")
    print("All KuroScript integration tests passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
