# The prelude

Every program can use the prelude's declarations without an import. It's written in Kuro
(`src/prelude/*.kuro`), embedded in `kuro`, and checked with every program. Generic declarations
cost nothing unless a program uses them, so a program that ignores the prelude compiles to the
same code as before.

- `prelude.kuro`: `Result<T, E>` and its methods. See [error-handling.md](error-handling.md).
- `arrays.kuro`: the array helpers below.
- `ops.kuro`: the operator traits `Add`, `Sub`, `Mul`, `Div`, `Rem` and `Neg`; implement one to
  give your type `+`, `-`, `*`, `/`, `%` or unary `-`. `Int` and `Float` satisfy them with their
  built-in operators.
- `strings.kuro`: the string helpers below. They aren't generic, so a program includes one only
  when one of its files mentions its name.

## Array helpers

| Function | Returns |
|---|---|
| `fold(xs, initial, step)` | `initial` combined with each element in turn by `step(acc, x)` |
| `any(xs, check)` / `all(xs, check)` | whether `check` holds for some / every element (`all` is true for an empty array) |
| `find(xs, check)` | the first element `check` holds for, or `null` |
| `position(xs, check)` | that element's index, or `null` |
| `count_if(xs, check)` | how many elements `check` holds for |
| `min_of(xs)` / `max_of(xs)` | the smallest / largest element (`T: Ord`), or `null` when empty |
| `flat_map(xs, f)` | the arrays `f` returns for each element, joined |
| `unique(xs)` | the elements with later repeats left out (`T: Eq`) |
| `chunks(xs, size)` | consecutive pieces of `size` elements; the last may be shorter; panics if `size <= 0` |
| `zip_with(a, b, f)` | `f(a[i], b[i])` for each index both arrays have |
| `zip(a, b)` | `(a[i], b[i])` for each index both arrays have |
| `enumerate(xs)` | `(i, xs[i])` for each index |
| `entries(m)` | the `(key, value)` pairs of a map, in key order |
| `sorted(xs)` | a sorted copy, smallest first (`T: Ord`); `xs` is unchanged (the `sort()` method sorts in place) |

```kuro
let scores = [72, 95, 64, 95, 88]
let total = fold(scores, 0, fn(acc: Int, x: Int) -> Int { return acc + x })
print("total {total}, best {max_of(scores) ?? 0}")
print(any(scores, fn(x: Int) -> Bool { return x < 65 }))
print(position(scores, fn(x: Int) -> Bool { return x > 90 }) ?? -1)
print(unique(scores))
print(chunks(scores, 2))
```

Output:

```text
total 414, best 95
true
1
[72, 95, 64, 88]
[[72, 95], [64, 95], [88]]
```

## String helpers

| Function | Returns |
|---|---|
| `pad_left(s, width, fill)` / `pad_right(s, width, fill)` | `s` with `fill` added on the left / right until it is at least `width` code points long |
| `lines(s)` | the lines of `s` without `\n` or `\r\n`; a final line ending adds no empty line |
| `words(s)` | the runs of characters between spaces, tabs and line breaks |
| `is_blank(s)` | whether `s` is empty or only spaces, tabs and line breaks |

```kuro
for row in [["apples", "3"], ["figs", "140"]] {
    print(pad_right(row[0], 8, ".") + pad_left(row[1], 5, " "))
}
print(words("  the quick\tbrown  fox "))
print(lines("one\r\ntwo\n").len())
print(is_blank(" \t"))
```

Output:

```text
apples..    3
figs....  140
["the", "quick", "brown", "fox"]
2
true
```

## Your names win

A prelude name never breaks a program that already uses it:

- Declaring a struct, enum or trait with the name of a prelude type leaves that prelude file out.
- Declaring a function or constant with the name of a prelude function replaces just that function.
- Locals can reuse prelude names freely, for example `let all = [1, 2]`.

Prelude functions never call each other, so replacing one doesn't change how another behaves.
