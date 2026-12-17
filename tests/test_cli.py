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
        if not os.environ.get("KURO_SKIP_NATIVE") and (os.environ.get("KURO_CXX") or any(shutil.which(c) for c in ("c++", "g++", "clang++"))):
            b = run_in(demo, "build")
            exe = demo / "target" / ("demo.exe" if os.name == "nt" else "demo")
            require(b.returncode == 0 and exe.is_file(), f"project build failed: {b.stdout} {b.stderr}")
        (demo / "kuro.toml").write_text('[package]\nname = "demo"\n[dependencies]\nfoo = "1.0"\n', encoding="utf-8")
        bad = run_in(demo, "run")
        require(bad.returncode == 1 and "line 4" in bad.stderr and "not supported" in bad.stderr,
                f"manifest error not reported: {bad.stderr}")
        require(run_in(root, "run").returncode == 1, "run without a file or project should fail")

    version = run("version")
    require(version.returncode == 0 and "KuroScript" in version.stdout, "version command failed")
    print("All KuroScript integration tests passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
