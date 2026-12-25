# Memory model and ownership

**Status:** the value model, reference counting and copy-on-write are implemented on both
backends. `var` parameters with static exclusivity checking are implemented and covered by
`tests/conformance/var_params.kuro`, `tests/conformance/error_var_param_index.kuro` (VM and
native), front-end unit tests and `tests/test_cli.py`. Everything under
[Planned](#planned) is not implemented yet.

## The model: mutable value semantics

Every Kuro type is a value type. Assigning a value or passing it to a function behaves as
if it were copied, and changing one variable never changes another:

```kuro
fn main() {
    var a = [1, 2]
    let b = a
    a.push(3)
    print(a)
    print(b)
}
```

Output:

```text
[1, 2, 3]
[1, 2]
```

User programs have no references or pointers. Values can still be mutated in place, part by
part (`grid[i][j] = v`, `p.x += 1`), so ordinary imperative code reads naturally. This
discipline is called mutable value semantics; Swift is built on it, and Hylo makes it the
whole language ([Racordon et al., JOT 2022](https://www.jot.fm/contents/issue_2022_02/article2);
[Hylo specification](https://hylo-lang.org/docs/reference/specification/)).

### How it is implemented

- Scalars (`Int`, `Float`, `Bool`) are stored inline.
- Strings, arrays, maps, structs, enums and closures are reference-counted heap objects in the
  VM (`src/runtime/value.hpp`). In the native backend, structs and enums are C++ values and
  arrays and maps hold a `std::shared_ptr` (`src/runtime/kuro_rt.hpp`).
- Copies share the object. A mutation first checks the count: if the object is shared it is
  copied (copy-on-write), so a mutation of a uniquely held value happens in place.
- **There are no reference cycles.** A value can only contain values that existed before it,
  and closures capture copies, so the object graph is always acyclic. Reference counting
  therefore frees everything, deterministically, as soon as the last owner goes away. There is
  no tracing garbage collector and no pause.

## Parameter conventions

| Convention | Declared as | Passed as | The callee may |
|---|---|---|---|
| read (default) | `x: T` | `f(x)` | read `x`; it is an immutable copy (shared, not physically copied) |
| mutate | `var x: T` | `f(&place)` | read and change `x`; the caller sees the final value |
| mutating receiver | `var self` | `value.method()` | change the receiver in place |

```kuro
fn push_twice(var xs: [Int], x: Int) {
    xs.push(x)
    xs.push(x)
}

fn swap<T>(var a: T, var b: T) {
    let t = a
    a = b
    b = t
}

struct Point {
    x: Int
    y: Int
}

fn main() {
    var xs = [1]
    push_twice(&xs, 7)
    var p = Point { x: 1, y: 2 }
    swap(&p.x, &p.y) // distinct fields of one struct may be passed together
    print(xs)
    print(p)
}
```

Output:

```text
[1, 7, 7]
Point { x: 2, y: 1 }
```

The `&` at the call site is required so that every possible change to a variable is visible
where the variable is used. The keyword is `var`, the same word that already marks mutable
bindings and mutating methods, rather than a new `inout`; Mojo made the same choice when it
renamed `inout` to `mut` so that the convention names what the callee may do
([Mojo v24.6 changelog](https://mojolang.org/releases/v0.24.6/)).

### Semantics: value-result passing

A call with `&` arguments:

1. evaluates the receiver, every argument, and the index expressions inside each `&place`,
   left to right;
2. begins the mutable accesses in the same order (array bounds are checked here);
3. runs the callee, which owns the values while it runs; and
4. stores the final values back into the places.

The bytecode VM implements this literally: it moves each value out of its place, so the callee
holds the only reference and mutates without copying, then writes the values back
(`Op::PlaceTake` / `Op::PlaceSet`; the callee's `Return` pushes its `var` parameters after the
result). The native backend passes C++ references (`T&`). Because no other code can observe
the places during the call (see below), both strategies give the same results, as the
conformance suite checks.

### The law of exclusivity

A mutable access must be exclusive for the whole call, the rule Swift calls the law of
exclusivity ([Swift ownership manifesto](https://github.com/swiftlang/swift/blob/main/docs/OwnershipManifesto.md);
[Swift 5 exclusivity enforcement](https://www.swift.org/blog/swift-5-exclusivity/)). Kuro
enforces it entirely at compile time:

- `&` arguments in one call, and a `var self` receiver, must not overlap. Two places overlap
  unless they diverge at different fields of the same struct, or at elements of the same array
  whose indices are different compile-time constants (Int literals or Int `const`s):
  `swap(&xs[0], &xs[1])` and `swap(&grid[0][1], &grid[1][0])` are accepted. An element with a
  run-time index may alias any other element of its array, so `swap(&xs[i], &xs[j])` is rejected
  (use a method on the array, or copy one element first). Bounds are still checked when each
  access begins, in argument order.
- A `&` argument must be a mutable place (a `var` variable, a `var` parameter, `var self`, or a
  field or array element of one) and must have exactly the parameter's type, because the call
  writes the value back. Map entries are not places, since the key may be missing.
- Closures cannot modify captured variables and cannot have `var` parameters, and functions with
  `var` parameters cannot be used as values. Together these mean no code other than the callee
  can reach a place during the call, so no runtime checks are needed.

Reading a variable in another argument of the same call is allowed and well defined, because all
arguments are evaluated before the accesses begin: `push_twice(&xs, xs.len())` passes the
length before the call.

## Recursive types

A struct or enum may contain values of its own type, directly or through other types, so trees,
expression trees and linked lists are written the obvious way:

```kuro
enum Expr {
    Num(Int)
    Add(Expr, Expr)
    Mul(Expr, Expr)
}

fn eval(e: Expr) -> Int {
    return match e {
        Expr.Num(n) => n,
        Expr.Add(a, b) => eval(a) + eval(b),
        Expr.Mul(a, b) => eval(a) * eval(b),
    }
}

struct Node { value: Int, next: Node? }

print(eval(Expr.Add(Expr.Num(2), Expr.Mul(Expr.Num(3), Expr.Num(4)))))
let list = Node { value: 1, next: Node { value: 2, next: null } }
print(list.next ?? list)
```

Output:

```text
14
Node { value: 2, next: null }
```

Recursion does not change the semantics: these are still values. Assigning a tree copies it (in
constant time, by sharing), and changing one copy never changes another. There is no `Box` to
write: the native backend stores each field or payload whose type leads back to the containing
type behind a shared, copy-on-write pointer, and the VM already stores every value that way.
Because values have no identity, a recursive value is always a tree, never a cycle, so reference
counting still frees it completely.

A type must have a finite value. `struct Node { next: Node }` and an enum whose every variant
contains the enum itself are rejected ("can never be constructed"); make the field optional or add
a variant without the recursion, such as `Leaf`.

Very deep values (a linked list of a million nodes) are destroyed and printed recursively and
can exhaust the native stack; see the known limitations in `STATUS.md`.

## Performance guidance

Prefer a `var` parameter to "pass a copy in, return the modified copy". In
`ys = add(ys, i)` the caller still holds `ys` while `add` modifies its parameter, so the array is
shared and copy-on-write copies it on every call, making a loop quadratic. With
`add(&ys, i)` the value is moved into the callee and mutated in place. On the bytecode VM,
200,000 appends through a `var` parameter took about 0.02 s in a local measurement, while
20,000 appends in the copy-and-return style took about 0.4 s.

## Why not a borrow checker or a tracing GC

- A borrow checker with lifetimes (Rust) gives the same guarantees for programs with references,
  but makes users reason about lifetimes. With no first-class references there is nothing for a
  lifetime to describe; exclusivity of `&` arguments is checked locally at each call.
- A tracing collector would be needed only for cycles, which the value model rules out. Reference
  counting keeps destruction deterministic, which is what future resource types (files, sockets)
  need.

The trade-offs are honest ones: data structures with sharing or back-pointers (graphs, doubly
linked lists) are written with indices into arrays, as in Hylo and in data-oriented C++; and
reference-count updates cost time, which the planned IR is expected to remove where uniqueness is
known ([Racordon et al.](https://www.jot.fm/contents/issue_2022_02/article2) describe these
optimizations).

## Planned

- **Consuming (`sink`) parameters and last-use moves**: let the compiler move a variable at its
  last use instead of sharing it, so `ys = f(ys)` stops copying. This needs the liveness analysis
  of the planned IR.
- **Reference-count elision** in the IR where a value is known to be unique.
- **Resource types** with deterministic cleanup that cannot be copied (files, sockets, locks).
- **Atomic counts or per-task heaps** once concurrency exists; counts are non-atomic today.
- **Projections** (Hylo-style `yield` subscripts) so a method can hand out mutable access to
  part of a value, such as an array element, without copying it.
