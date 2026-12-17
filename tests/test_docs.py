#!/usr/bin/env python3
"""Checks the code examples in the repository's Markdown files.

Every fenced block tagged `kuro` must pass `kuro check`. When such a block is followed by a
line starting with "Output" and then a `text` block, the program is also run on the VM and
its stdout must match that block exactly. Use a different fence tag (for example `text`)
for sketches of syntax that is not implemented yet.

Usage: tests/test_docs.py <path-to-kuro>
"""
from __future__ import annotations

import pathlib
import re
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
BLOCK = re.compile(r"^```kuro\n(.*?)^```\n(?:\s*Output[^\n]*\n+```text\n(.*?)^```)?", re.S | re.M)
SKIP = {"build", "target", ".git", "node_modules"}


def main() -> int:
    kuro = str(pathlib.Path(sys.argv[1]).resolve())
    failures, count = [], 0
    for md in sorted(ROOT.rglob("*.md")):
        if SKIP & set(md.relative_to(ROOT).parts) or any(p.endswith(".kuro-build") for p in md.parts):
            continue
        text = md.read_text(encoding="utf-8")
        for m in BLOCK.finditer(text):
            count += 1
            line = text.count("\n", 0, m.start()) + 1
            where = f"{md.relative_to(ROOT)}:{line}"
            with tempfile.TemporaryDirectory() as d:
                src = pathlib.Path(d) / "example.kuro"
                src.write_text(m.group(1), encoding="utf-8")
                check = subprocess.run([kuro, "check", str(src)], capture_output=True, text=True)
                if check.returncode != 0:
                    failures.append(f"{where}: kuro check failed:\n{check.stderr}")
                    continue
                if m.group(2) is not None:
                    run = subprocess.run([kuro, "run", str(src)], capture_output=True, text=True)
                    if run.returncode != 0 or run.stdout != m.group(2):
                        failures.append(f"{where}: output differs\nexpected:\n{m.group(2)}got:\n{run.stdout}{run.stderr}")
    for f in failures:
        print(f, file=sys.stderr)
    print(f"{count} documentation example(s) checked, {len(failures)} failed")
    return 1 if failures or count == 0 else 0


if __name__ == "__main__":
    raise SystemExit(main())
