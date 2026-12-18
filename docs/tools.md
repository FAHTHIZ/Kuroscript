# Command-line tools

This page covers the interactive and maintenance tools. The language server is described in
[editors.md](editors.md); `kuro help` lists every command.

## `kuro repl`

An interactive session on the bytecode VM.

```text
$ kuro repl
KuroScript 0.2.0-dev REPL. Type :help for commands, :quit to leave.
kuro> let langs = ["kuro", "nim", "zig"]
kuro> langs.len()
3
kuro> fn shout(s: String) -> String {
  ...     return s.upper() + "!"
  ... }
kuro> shout(langs[0])
KURO!
kuro> :type langs
[String]
```

- An expression that has a value is printed. Statements and declarations (`let`, `var`, `fn`,
  `struct`, `enum`, `impl`, `const`, `import`) are kept for the rest of the session.
- Input continues on the next line while a `(`, `[` or `{` is open.
- An entry with a type error or a runtime error is reported and discarded; the session keeps
  everything accepted before it. `exit(n)` ends the session with status `n`.
- Commands: `:type <expr>`, `:load <file>`, `:show` (what was accepted), `:reset`, `:help`, `:quit`.
- With standard input not a terminal (or `--quiet`), the banner and prompts are omitted, so
  `kuro repl < script.txt` prints only program output and diagnostics.

How it works: the VM and compiler are unchanged. Each entry is appended to the accepted source,
the whole session is type checked as one program and run on a fresh VM, and only output beyond
what earlier entries printed is shown. The results of `input()` and `write_file()` are recorded
the first time and returned unchanged when earlier entries are replayed, so they neither wait for
input again nor rewrite files. The costs of this design (each entry re-runs the session, and
top-level names cannot be redeclared) are listed in [STATUS.md](../STATUS.md).

## `kuro doctor`

Checks that the toolchain works on this machine and explains how to fix what does not:

```text
$ kuro doctor
ok    kuro 0.2.0-dev on linux-x86_64
ok    bytecode VM runs programs (kuro run, kuro test, kuro repl)
ok    C++ compiler: c++ - c++ (Ubuntu 15.2.0) 15.2.0
ok    native backend builds and runs executables (kuro build)
ok    project demo 0.1.0 (/home/me/demo/kuro.toml)
ok    entry /home/me/demo/src/main.kuro type checks

0 problems, 0 warnings
```

The native check builds a small program with the same compiler `kuro build` would choose
(`KURO_CXX`, then `c++`, `g++`, `clang++`) and compares its output with the VM's. A missing
compiler is a warning (only `kuro build` needs it); a compiler that does not run, a failed native
build, an invalid `kuro.toml` or an unreadable entry file are problems, and make the exit status 1.

## `kuro doc --html`

`kuro doc` writes one Markdown page per source file. With `--html` it writes the same content
as self-contained HTML pages (no external CSS or scripts; follows the system light/dark setting)
plus an `index.html` linking them. Output goes to `-o <dir>`, or `doc/` for a file and
`target/doc/` inside a project.
