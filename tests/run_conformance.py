#!/usr/bin/env python3
"""Backend conformance tests.

Every tests/conformance/*.kuro program has a golden file (*.expected) holding its exact
stdout, stderr and exit code. The program must produce exactly that on the bytecode VM
(`kuro run`) and, when a C++17 compiler is available, as a native executable
(`kuro build`). Set KURO_SKIP_NATIVE=1 to test only the VM.

Usage: run_conformance.py <path-to-kuro> [--update]
"""
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SUITE = os.path.join(HERE, "conformance")


def render(proc):
    return f"{proc.stdout}--- stderr\n{proc.stderr}--- exit {proc.returncode}\n"


def run(cmd, cwd):
    return subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, timeout=120, stdin=subprocess.DEVNULL)


def have_cxx():
    if os.environ.get("KURO_SKIP_NATIVE"):
        return False
    if os.environ.get("KURO_CXX"):
        return True
    return any(shutil.which(c) for c in ("c++", "g++", "clang++"))


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    kuro = os.path.abspath(sys.argv[1])
    update = "--update" in sys.argv[2:]
    native = have_cxx()
    programs = sorted(f for f in os.listdir(SUITE) if f.endswith(".kuro"))
    failures = 0
    tmp = tempfile.mkdtemp(prefix="kuro-conf-")
    try:
        for name in programs:
            golden_path = os.path.join(SUITE, name[:-5] + ".expected")
            vm = render(run([kuro, "run", name], SUITE))
            if update:
                with open(golden_path, "w", encoding="utf-8", newline="\n") as f:
                    f.write(vm)
                print(f"updated {name}")
                continue
            with open(golden_path, encoding="utf-8") as f:
                golden = f.read()
            results = [("vm", vm)]
            if native:
                exe = os.path.join(tmp, name[:-5] + (".exe" if os.name == "nt" else ""))
                build = run([kuro, "build", name, "-o", exe], SUITE)
                if build.returncode != 0:
                    results.append(("native", "BUILD FAILED\n" + build.stdout + build.stderr))
                else:
                    results.append(("native", render(run([exe], SUITE))))
            for backend, got in results:
                if got == golden:
                    print(f"ok   {backend:6} {name}")
                else:
                    failures += 1
                    print(f"FAIL {backend:6} {name}")
                    import difflib
                    for line in difflib.unified_diff(golden.splitlines(), got.splitlines(), "expected", backend, lineterm="", n=2):
                        print("    " + line)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    if not native and not update:
        print("note: native backend not tested (no C++ compiler or KURO_SKIP_NATIVE set)")
    print(f"{len(programs)} programs, {failures} failures")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
