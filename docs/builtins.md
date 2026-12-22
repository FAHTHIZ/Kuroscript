# Built-in functions and methods

Status: **reference**. These are part of the compiler (not the [prelude](prelude.md)), behave the
same on the bytecode VM and in native builds, and are what `kuro lsp` offers in completion and
hover. Each entry was checked against both backends.

Two kinds of failure apply, as in [error-handling.md](error-handling.md): an expected miss
(nothing found, text that does not parse) returns `null`; a misuse (an index or range out of
bounds, a negative count) stops the program with a runtime error and a stack trace.

## Free functions

| function | result | notes |
| --- | --- | --- |
| `print(value)` / `eprint(value)` | `Void` | Writes the value and a newline to standard output / standard error. |
| `str(value)` | `String` | The same text `print` would write. |
| `len(value)` | `Int` | Code points of a `String`, elements of an array or map. Same as `value.len()`. |
| `int(x)` | `Int` | Truncates a `Float` toward zero (`int(-2.9)` is `-2`); out of range is a runtime error. |
| `float(x)` | `Float` | |
| `parse_int(text)` | `Int?` | Base 10 with an optional `+` or `-`; surrounding spaces, tabs and newlines are ignored. `"0x10"`, `"1 2"` and out-of-range values give `null`. |
| `parse_float(text)` | `Float?` | Decimal or exponent form (`"1e3"`); surrounding whitespace ignored. `inf`, `nan` and hex give `null`. |
| `sqrt`, `floor`, `ceil`, `sin`, `cos` | `Float` | Take a `Float`; angles are radians. |
| `round(x)` | `Float` | Half away from zero: `round(2.5)` is `3.0`, `round(-2.5)` is `-3.0`. |
| `pow(base, exp)` | `Float` | |
| `abs(x)` | same as `x` | `Int` or `Float`; `abs` of the smallest `Int` is a runtime error. |
| `min(a, b)` / `max(a, b)` | same as the arguments | Two `Int`s or two `Float`s. |
| `assert(cond, message = "assertion failed")` | `Void` | Runtime error when `cond` is false. |
| `panic(message)` | `Void` | Stops the program with a runtime error. |
| `exit(code)` | `Void` | Exits with the status code. |
| `input()` | `String?` | One line from standard input, without the newline; `null` at end of input. |
| `read_file(path)` | `String?` | The whole file; `null` if it cannot be read. |
| `write_file(path, contents)` | `Bool` | Replaces the file; `false` on failure. |
| `args()` | `[String]` | Arguments after the program (`kuro run app.kuro a b`). |
| `env(name)` | `String?` | An environment variable, `null` if unset. |
| `clock()` | `Float` | Monotonic seconds, for measuring durations. |

## `String`

Strings are UTF-8. Lengths and positions count Unicode code points, not bytes.

| method | result | notes |
| --- | --- | --- |
| `len()` | `Int` | `"héllo".len()` is `5`. |
| `contains(part)`, `starts_with(prefix)`, `ends_with(suffix)` | `Bool` | |
| `find(part)` | `Int?` | Code-point position of the first match, `null` if absent: `"héllo".find("l")` is `2`. |
| `slice(start, end)` | `String` | Code points `start` up to (not including) `end`. Requires `0 <= start <= end <= len()`, otherwise a runtime error. |
| `split(separator)` | `[String]` | `"a,b,,c".split(",")` keeps the empty piece; `"".split(",")` is `[""]`; an empty separator splits into code points. |
| `chars()` | `[String]` | One string per code point. |
| `trim()` | `String` | Removes leading and trailing spaces, tabs, `\n` and `\r`. |
| `upper()`, `lower()` | `String` | ASCII letters only; other characters are unchanged (`"é".upper()` is `"é"`). |
| `replace(from, to)` | `String` | Every non-overlapping occurrence; an empty `from` returns the string unchanged. |
| `repeat(count)` | `String` | `count` of `0` gives `""`; a negative count is a runtime error. |

Strings compare with `==`, `!=`, `<`, `<=`, `>`, `>=` (byte order, which is code-point order for
UTF-8) and join with `+`. Inside a string literal `{expr}` interpolates and `\{` is a literal brace.

## Arrays `[T]`

Methods marked "modifies" need a `var` receiver (`let` arrays and temporaries are rejected at
compile time).

| method | result | notes |
| --- | --- | --- |
| `len()` | `Int` | |
| `push(value)` | `Void` | Modifies. Appends. |
| `pop()` | `T?` | Modifies. Removes and returns the last element; `null` when empty. |
| `insert(index, value)` | `Void` | Modifies. `0 <= index <= len()`, otherwise a runtime error. |
| `remove(index)` | `T` | Modifies. Removes and returns the element; an index out of bounds is a runtime error. |
| `clear()` | `Void` | Modifies. |
| `sort()` | `Void` | Modifies. Ascending, for `Int`, `Float`, `String` or a type parameter bounded by `Ord`. For a sorted copy use the prelude's `sorted(xs)`. |
| `contains(value)` | `Bool` | Needs elements that support `==` (see [generics.md](generics.md)). |
| `index_of(value)` | `Int?` | First position, `null` if absent. |
| `first()`, `last()` | `T?` | `null` when empty. |
| `slice(start, end)` | `[T]` | Elements `start` up to `end`; same bounds rule as `String.slice`. |
| `reversed()` | `[T]` | A reversed copy. |
| `join(separator)` | `String` | `[String]` only: `["a", "b"].join("+")` is `"a+b"`. Convert first with `map(fn(x) => str(x))`. |
| `map(transform)` | `[U]` | `[1, 2].map(fn(x: Int) => x * 2)` is `[2, 4]`. |
| `filter(keep)` | `[T]` | Elements for which `keep` returns `true`. |

`xs[i]` with `i` out of bounds is a runtime error. `==` compares arrays element by element.

## Maps `[K: V]`

Maps iterate (`for k in m`), print and list their keys in ascending key order, whatever the
insertion order.

| method | result | notes |
| --- | --- | --- |
| `len()` | `Int` | |
| `get(key)` | `V?` | `null` if the key is absent. `m[key]` is the same. |
| `contains(key)` | `Bool` | |
| `remove(key)` | `V?` | Modifies. Returns the removed value, `null` if the key was absent. |
| `keys()` | `[K]` | Ascending. |
| `values()` | `[V]` | In key order. |

`m[key] = value` inserts or replaces. Because `m[key]` is optional, entries cannot be changed in
place (`m[k].push(x)` does not compile); read the value, change it, and store it back.

## Methods you add

Built-in types get new methods through a trait:

```kuro
trait Shout { fn shout(self) -> String }
impl Shout for String {
    fn shout(self) -> String { return self.upper() + "!" }
}
print("hi".shout())   // HI!
```

This works for `String`, `Int`, `Float` and `Bool`. A trait method cannot reuse a built-in
method's name (`'len' is already a built-in method of String`).
