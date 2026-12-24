# Error handling

Status: **implemented** (both backends, conformance-tested). This is the design record for how
KuroScript programs report and handle failure.

## Summary

KuroScript has two kinds of failure and keeps them apart:

1. **Bugs** (an index out of range, Int overflow, `unwrap()` on an error, an explicit `panic`)
   stop the program with a stack trace. They are not caught or recovered from.
2. **Expected failures** (a file is missing, input does not parse) are ordinary values:
   `Result<T, E>` or an optional `T?`. The type says a call can fail, and the caller must deal
   with it before it can use the value.

The postfix `?` operator propagates an expected failure to the caller in one character, and the
`?` stays visible at the call site.

```kuro
fn parse_digit(c: String) -> Result<Int, String> {
    var i = 0
    for d in "0123456789".chars() {
        if d == c { return Ok(i) }
        i += 1
    }
    return Err("not a digit: '{c}'")
}

fn parse_number(s: String) -> Result<Int, String> {
    if s.len() == 0 { return Err("empty input") }
    var n = 0
    for c in s.chars() {
        n = n * 10 + parse_digit(c)?
    }
    return Ok(n)
}

fn add(a: String, b: String) -> Result<Int, String> {
    return Ok(parse_number(a)? + parse_number(b)?)
}

print(add("12", "30"))
print(add("12", "3x"))
match add("", "1") {
    Ok(n) => print("sum {n}")
    Err(e) => print("failed: {e}")
}
```

Output:

```text
Result.Ok(42)
Result.Err("not a digit: 'x'")
failed: empty input
```

## `Result<T, E>`

`Result` is a generic enum declared in the **prelude**, a KuroScript source file
(`src/prelude/prelude.kuro`) that is built into the compiler and checked together with every
program. Because it is ordinary KuroScript, it has no special cases in either backend. Like every
generic in KuroScript it is monomorphized (see [generics.md](generics.md)), so a program that
never uses `Result` pays nothing for it.

```text
enum Result<T, E> {
    Ok(T)
    Err(E)
}
```

- Construct values with `Ok(value)` and `Err(error)`, or `Result.Ok(value)` and
  `Result.Err(error)`. The type arguments come from the expected type, usually the function's
  return type. `let r = Ok(3)` alone is an error ("cannot infer type parameter 'E'"); write
  `let r: Result<Int, String> = Ok(3)` instead.
- Patterns use the bare variant names: `Ok(v) => ...`, `Err(e) => ...`. A `match` must cover
  both, as with every enum.
- If a program declares its own type named `Result`, the prelude is left out and the program's
  declaration is used instead, so adding a name to the prelude cannot break existing code.

### Methods

| Method | Returns | Meaning |
|---|---|---|
| `is_ok()` / `is_err()` | `Bool` | Which variant it is |
| `ok()` / `err()` | `T?` / `E?` | The value (or error), or `null` |
| `unwrap_or(fallback)` | `T` | The value, or `fallback` |
| `map(f)` | `Result<U, E>` | Applies `f` to the value |
| `map_err(f)` | `Result<T, F>` | Applies `f` to the error (use it to convert error types) |
| `and_then(f)` | `Result<U, E>` | Chains another fallible step |
| `unwrap()` | `T` | The value; **panics** on an error (needs `E: Show`) |
| `expect(message)` | `T` | Like `unwrap`, with your message first |

```kuro
fn first(xs: [Int]) -> Result<Int, String> {
    if xs.len() == 0 { return Err("empty list") }
    return Ok(xs[0])
}

let good = first([4, 5])
let bad = first([])
print(good.map(fn(x: Int) -> Int { return x * 10 }))
print(bad.unwrap_or(-1))
print(bad.ok() ?? 0)
print(bad.map_err(fn(e: String) -> Int { return e.len() }))
print(good.unwrap())
```

Output:

```text
Result.Ok(40)
-1
0
Result.Err(10)
4
```

## The `?` operator

`expr?` is a postfix operator:

- On a `Result<T, E>`: if it is `Ok(v)`, the expression evaluates to `v`. If it is `Err(e)`, the
  enclosing function returns `Err(e)` immediately. The function must return a `Result` with the
  **same** error type `E`. `T` may differ.
- On an optional `T?`: if it holds a value, the expression evaluates to that value. Otherwise the
  enclosing function returns `null`. The function must return an optional.

```kuro
fn first_even(xs: [Int]) -> Int? {
    for x in xs {
        if x % 2 == 0 { return x }
    }
    return null
}

fn half_of_first_even(xs: [Int]) -> Int? {
    return first_even(xs)? / 2
}

print(half_of_first_even([1, 3, 8]))
print(half_of_first_even([1, 3]))
```

Output:

```text
4
null
```

Rules the checker enforces, each with its own diagnostic:

| Situation | Diagnostic |
|---|---|
| `?` at the top level of a script | `'?' cannot be used at the top level of a script` |
| `?` on a Result in a function that does not return a Result | `'?' on a Result requires the enclosing function to return a Result` |
| `?` on an optional in a function that does not return an optional | `'?' on an optional value requires the enclosing function to return an optional` (the help suggests `??`) |
| Error types differ | `'?' cannot propagate an error of type String from a function whose error type is Int` (the help suggests `map_err`) |
| `?` in a closure whose return type is inferred | `'?' needs the closure's return type to be declared` |
| `?` on anything else | `'?' requires a Result or an optional value, found Int` |

`?` works in methods (including `var self` methods; mutations made before the early return are
kept, as with any `return`), in closures with a declared return type, and in generic functions.

### Lowering

Both backends lower `e?` the same way: evaluate `e` once into a temporary, test it, and either
return early or continue with the unwrapped value. The VM emits `Store t; Load t; EnumTag;
Int 1; Eq; JumpIfFalse ok; Load t; EnumField 0; MakeEnum <ret Result>, Err, 1; Return; ok:
Load t; EnumField 0`. The native backend emits `if (t.tag == 1) return mkN_1(std::move(t.p1_0));`.
There is no unwinding and no hidden allocation. The cost is one tag test, the same as the
`match` you would otherwise write by hand.

## Loops over optionals: `while let`

`while let name = expression { ... }` repeats its block for as long as an optional expression
produces a value, binding the unwrapped value to an immutable `name` that is visible only inside
the block. The expression is evaluated again before every iteration (also after `continue`), so it
is usually a call that makes progress, such as `pop()` or an iterator-like `var self` method. A
non-optional expression is an error: `'while let' requires an optional value, found Int`.

```kuro
struct Lines {
    items: [String]
    at: Int
}

impl Lines {
    fn next(var self) -> String? {
        if self.at >= self.items.len() { return null }
        self.at += 1
        return self.items[self.at - 1]
    }
}

var input = Lines { items: ["3", "x", "4"], at: 0 }
var sum = 0
while let line = input.next() {
    let n = parse_int(line) ?? 0
    sum += n
}
print(sum)
```

Output:

```text
7
```

To loop while a `Result` is `Ok`, turn it into an optional with `.ok()`: `while let v = step().ok()`.

## Why this design

- **Errors are values, and propagation is marked.** Swift's rationale argues for "marked
  propagation", a lightweight bit of syntax on every call that can fail, so readers see where
  control can leave a function, and against table-based unwinding for ordinary errors
  ([Swift Error Handling Rationale](https://github.com/swiftlang/swift/blob/main/docs/ErrorHandlingRationale.md)).
  Joe Duffy's account of Midori reaches the same split: fail-fast "abandonment" for bugs, and
  statically checked, explicitly marked recoverable errors
  ([The Error Model](https://joeduffyblog.com/2016/02/07/the-error-model/)).
- **Borrowed from Rust:** `Result<T, E>` plus a postfix `?` that "unwraps valid values or returns
  erroneous values, propagating them to the calling function", on both `Result` and `Option`
  ([Rust Reference](https://doc.rust-lang.org/reference/expressions/operator-expr.html)). Postfix
  placement chains naturally (`a()?.b()?`) and keeps the happy path readable.
- **Avoided from Go:** a separate `error` return value that the compiler does not force you to
  check, plus the `if err != nil { return err }` boilerplate after every call. Go's own attempts
  at shorter syntax (the `try` built-in) were withdrawn after long debate
  ([Go blog](https://go.dev/blog/error-syntax);
  [proposal 32437](https://go.googlesource.com/proposal/+/a529243e622b84ca416a3e9da57f2ea6d7d8dd2c/design/32437-try-builtin.md)).
  In KuroScript the value cannot be used without unwrapping the `Result`, so ignoring an error
  is visible in the code.
- **Avoided from exceptions:** unchecked exceptions make every call a possible hidden exit, and
  unwinding has a real cost. Swift's documentation states plainly that its error handling
  "doesn't involve unwinding the call stack"
  ([Swift book](https://docs.swift.org/latest/documentation/the-swift-programming-language/errorhandling/)).
- **Deliberately simpler than Rust (for now):** Rust's `?` calls `From::from` on the error, which
  is convenient but hides a conversion. KuroScript requires the error types to match and asks you
  to convert explicitly with `map_err(...)?`. Implicit conversion can be added later, through a
  conversion trait, without breaking programs. Taking it away later would break them.

## Planned

- Automatic error conversion through a `From`-style trait (after supertraits and associated types).
- A standard `Error` trait (message plus optional cause) and error types for the I/O built-ins.
  Today `read_file` and `parse_int` return optionals, which say that something failed but not why.
- `try`-blocks or `catch` sugar for handling several fallible steps locally.
