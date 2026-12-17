# Benchmarks

Small, real workloads implemented the same way in KuroScript, Python, JavaScript (Node.js)
and C. `run.py` checks that every implementation prints the same answer before it reports a
time, so a number is only published for programs that computed the same result.

| Program | What it stresses |
|---|---|
| `fib` | recursive calls (fib(30), 1.6 million calls) |
| `sieve` | Bool array writes in tight loops (primes up to 5 million) |
| `mandel` | Float arithmetic and `while` loops (400×400 grid, 100 iterations) |
| `sort` | building and sorting one million Ints |
| `wordfreq` | string concatenation and map updates (300 000 words) |

Run them yourself:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build
python3 benchmarks/run.py build/kuro --runs 5
```

## Results

Recorded on 2026-12-17. Median of 3 runs, wall-clock seconds, including process start-up
(and, for `kuro run`, parsing, type checking and bytecode generation). Lower is better.

Machine: Intel Xeon @ 2.90 GHz (2 cores, cloud VM), Linux 6.1. KuroScript 0.2.0-dev
(Release build, GCC 15.2), native code built by `kuro build` (GCC 15.2, `-O2`),
Python 3.14.8, Node.js 20.20.2, C compiled with GCC 15.2 `-O2`.

| Benchmark | KuroScript VM | KuroScript native | Python | Node.js | C -O2 |
|---|---:|---:|---:|---:|---:|
| fib | 0.147 | 0.010 | 0.093 | 0.088 | 0.002 |
| sieve | 1.947 | 0.094 | 1.409 | 0.223 | 0.021 |
| mandel | 1.211 | 0.029 | 1.976 | 0.113 | 0.028 |
| sort | 0.181 | 0.094 | 0.649 | 0.430 | 0.141 |
| wordfreq | 0.205 | 0.076 | 0.350 | 0.104 | n/a |

`wordfreq` has no C version because C has no standard hash map; a hand-written one would
measure the hash map rather than the language.

## What the numbers say (and do not say)

- Native KuroScript matches C on Float-heavy code (`mandel`) and is faster than Node.js on
  all five programs here. It is slower than C where safety checks sit on the hot path:
  every Int operation is overflow-checked, every array access is bounds-checked, and every
  call maintains a shadow frame for stack traces (`fib`: 5× C, `sieve`: 4.5× C).
- `sort` native beats this C version because `qsort` calls its comparator through a
  function pointer while KuroScript's sort is a typed `std::stable_sort`. This is a
  library difference, not a language one.
- The bytecode VM is currently **slower than CPython 3.14** on call-heavy (`fib`) and
  array-store-heavy (`sieve`) code, and faster on `mandel`, `sort` and `wordfreq`. VM
  dispatch and array stores are the next optimisation targets; this table will be updated
  with measured results, not estimates.
- Five micro-benchmarks on one machine are not a general performance claim.
