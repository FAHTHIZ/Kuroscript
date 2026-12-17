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

Recorded on 2026-12-17. Median of 5 runs, wall-clock seconds, including process start-up
(and, for `kuro run`, parsing, type checking and bytecode generation). Lower is better.

Machine: Intel Xeon @ 2.90 GHz (2 cores, cloud VM), Linux 6.1. KuroScript 0.2.0-dev
(Release build, GCC 15.2), native code built by `kuro build` (GCC 15.2, `-O2`),
Python 3.14.8, Node.js 20.20.2, C compiled with GCC 15.2 `-O2`.

| Benchmark | KuroScript VM | KuroScript native | Python | Node.js | C -O2 |
|---|---:|---:|---:|---:|---:|
| fib | 0.139 | 0.010 | 0.094 | 0.080 | 0.002 |
| sieve | 1.693 | 0.093 | 1.339 | 0.178 | 0.020 |
| mandel | 0.910 | 0.028 | 1.913 | 0.104 | 0.029 |
| sort | 0.191 | 0.097 | 0.685 | 0.445 | 0.142 |
| wordfreq | 0.192 | 0.076 | 0.406 | 0.096 | n/a |

### VM optimisation log

Same machine, same programs. Each change was kept only if the test suite (including the
VM-vs-native conformance run) still passed.

| Change | fib | sieve | mandel |
|---|---:|---:|---:|
| Baseline (bytecode v2) | 0.147 | 1.947 | 1.211 |
| Stack pointer in a register; typed Int comparisons (`LtI` etc.); `IndexLocal`; `x += k` → `IncLocal` (bytecode v3) | 0.139 | 1.693 | 0.910 |

Tried and reverted: GCC computed-goto ("threaded") dispatch. Routing handlers through a
shared `goto` (needed so destructors run) left GCC with a single indirect jump, and it
measured slightly slower than the `switch`, so the simpler code stayed.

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
- The bytecode VM is still **slower than CPython 3.14** on call-heavy (`fib`, about 1.5×)
  and array-store-heavy (`sieve`, about 1.25×) code, and faster on `mandel`, `sort` and
  `wordfreq`. A tight Int counting loop runs about 3× faster than the same loop in CPython.
  The remaining gap is instruction count (each `for` iteration copies its counter, and
  calls go through a general frame push); a register-based IR is the planned fix. Use
  `kuro build` when speed matters.
- Five micro-benchmarks on one machine are not a general performance claim.
