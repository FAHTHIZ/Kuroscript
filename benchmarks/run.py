#!/usr/bin/env python3
"""Runs the benchmark programs and prints a Markdown table of median wall-clock times.

Every implementation of a benchmark must print the same output; a mismatch aborts the run,
so results are only reported for programs that computed the same answer.

Usage: benchmarks/run.py <path-to-kuro> [--runs N]
Optional baselines are used when found on PATH: python3, node, cc (C at -O2).
"""
import os
import platform
import shutil
import statistics
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
BENCHES = ["fib", "sieve", "mandel", "sort", "wordfreq"]


def timed(cmd, runs):
    out, times = None, []
    for _ in range(runs):
        t0 = time.perf_counter()
        p = subprocess.run(cmd, cwd=HERE, capture_output=True, text=True, timeout=600)
        times.append(time.perf_counter() - t0)
        if p.returncode != 0:
            raise RuntimeError(f"{cmd} failed: {p.stderr}")
        out = p.stdout
    return statistics.median(times), out


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    kuro = os.path.abspath(sys.argv[1])
    runs = int(sys.argv[sys.argv.index("--runs") + 1]) if "--runs" in sys.argv else 5
    tmp = tempfile.mkdtemp(prefix="kuro-bench-")
    cc = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
    columns = ["KuroScript VM", "KuroScript native", "Python", "Node.js", "C -O2"]
    rows = []
    try:
        for b in BENCHES:
            impls = {"KuroScript VM": [kuro, "run", f"{b}.kuro"]}
            exe = os.path.join(tmp, b)
            subprocess.run([kuro, "build", f"{b}.kuro", "-o", exe], cwd=HERE, check=True, capture_output=True)
            impls["KuroScript native"] = [exe]
            if shutil.which("python3") and os.path.exists(os.path.join(HERE, f"{b}.py")):
                impls["Python"] = ["python3", f"{b}.py"]
            if shutil.which("node") and os.path.exists(os.path.join(HERE, f"{b}.js")):
                impls["Node.js"] = ["node", f"{b}.js"]
            if cc and os.path.exists(os.path.join(HERE, f"{b}.c")):
                cexe = os.path.join(tmp, b + "_c")
                subprocess.run([cc, "-O2", "-o", cexe, f"{b}.c"], cwd=HERE, check=True)
                impls["C -O2"] = [cexe]
            results, expected = {}, None
            for name, cmd in impls.items():
                t, out = timed(cmd, runs)
                if expected is None:
                    expected = out
                elif out != expected:
                    raise RuntimeError(f"{b}: {name} printed {out!r}, expected {expected!r}")
                results[name] = t
            rows.append((b, results))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    print(f"Median of {runs} runs, wall-clock seconds (includes process start-up and, for the VM, compilation).\n")
    print(f"Machine: {platform.processor() or platform.machine()}, {os.cpu_count()} cores, {platform.system()} {platform.release()}\n")
    print("| Benchmark | " + " | ".join(columns) + " |")
    print("|---|" + "---:|" * len(columns))
    for b, r in rows:
        print(f"| {b} | " + " | ".join(f"{r[c]:.3f}" if c in r else "n/a" for c in columns) + " |")
    return 0


if __name__ == "__main__":
    sys.exit(main())
