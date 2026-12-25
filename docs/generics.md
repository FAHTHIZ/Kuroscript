# Generics and traits

**Status:** implemented (since the generics increment), covered by `tests/conformance/generics.kuro` and
`tests/conformance/explicit_type_args.kuro` (VM and native), `tests/unit/frontend_tests.cpp`, `tests/test_cli.py`, and `tests/test_lsp.py`.
The parts listed under [Not implemented yet](#not-implemented-yet) are planned, not available.

## Using generics

Functions, structs, and enums take type parameters in angle brackets. Type arguments are
inferred from the arguments and from the expected type, or written explicitly at the call
(see [Explicit type arguments](#explicit-type-arguments)).

```kuro
struct Box<T> {
    value: T
}

impl Box {
    fn new(value: T) -> Box<T> {
        return Box { value: value }
    }

    fn map<U>(self, f: fn(T) -> U) -> Box<U> {
        return Box { value: f(self.value) }
    }
}

enum Maybe<T> {
    Just(T)
    Nothing
}

fn largest<T: Ord>(xs: [T]) -> T? {
    var best = xs.first()
    for x in xs {
        if let b = best {
            if x > b {
                best = x
            }
        }
    }
    return best
}

fn main() {
    let b = Box.new(20)
    print(b.map(fn(x) => x * 2).value) // 40
    print(largest(["pear", "fig"])) // pear
    let nothing: Maybe<Int> = Maybe.Nothing // unit variants need an expected type
    print(nothing)
}
```

Output:

```text
40
pear
Maybe.Nothing
```

The parameters of a generic struct or enum are in scope in its `impl` blocks, so `impl Box`
(not `impl Box<T>`) is written once and methods use `T` directly. `Self` names the implemented
type inside `impl` and `trait` blocks.

## Traits

A trait declares methods. Methods without a body are required; methods with a body are
provided and may be overridden. `impl Trait for Type` implements it for a struct, an enum, or
one of `Int`, `Float`, `Bool`, `String`.

```kuro
trait Describe {
    fn describe(self) -> String

    fn shout(self) -> String {
        return self.describe().upper() + "!"
    }
}

trait Zero {
    fn zero() -> Self
    fn add(self, other: Self) -> Self
}

struct Point {
    x: Int
    y: Int
}

impl Describe for Point {
    fn describe(self) -> String {
        return "({self.x}, {self.y})"
    }
}

impl Zero for Int {
    fn zero() -> Int {
        return 0
    }

    fn add(self, other: Int) -> Int {
        return self + other
    }
}

fn total<T: Zero>(xs: [T]) -> T {
    var acc = T.zero() // static trait methods are called on the type parameter
    for x in xs {
        acc = acc.add(x)
    }
    return acc
}

fn main() {
    print(Point { x: 1, y: 2 }.shout()) // (1, 2)!
    print(total([1, 2, 3])) // 6
}
```

Output:

```text
(1, 2)!
6
```

A `where` clause makes an implementation conditional on bounds of the type's parameters:

```kuro
trait Describe {
    fn describe(self) -> String
}

struct Box<T> {
    value: T
}

impl Describe for Int {
    fn describe(self) -> String {
        return "int {self}"
    }
}

// Box<T> implements Describe only when T does; Box<Bool> does not.
impl Describe for Box where T: Describe {
    fn describe(self) -> String {
        return "box of " + self.value.describe()
    }
}

fn main() {
    print(Box { value: 3 }.describe())
}
```

Output:

```text
box of int 3
```

Plain `impl Type where T: Bound { ... }` blocks add methods that exist only for matching
instances in the same way.

### Supertraits

`trait Greeter: Named` makes `Named` a supertrait of `Greeter`: every type that implements
`Greeter` must also implement `Named`, so a bound `T: Greeter` gives access to `Named`'s
methods as well, and `Greeter`'s provided methods can call them on `self`. Supertraits are
inherited (`trait Loud: Greeter` brings `Named` too) and may include built-in traits, which
lets provided methods use their operators:

```kuro
trait Named {
    fn name(self) -> String
}

trait Greeter: Named + Eq {
    fn greeting(self) -> String

    fn greet(self) -> String {
        return "{self.greeting()}, {self.name()}"
    }

    fn same(self, other: Self) -> Bool {
        return self == other // Eq is a supertrait
    }
}

struct Person {
    first: String
}

impl Named for Person {
    fn name(self) -> String {
        return self.first
    }
}

impl Greeter for Person {
    fn greeting(self) -> String {
        return "hello"
    }
}

fn label<T: Named>(x: T) -> String {
    return "<{x.name()}>"
}

fn introduce<T: Greeter>(x: T) -> String {
    return label(x) + " " + x.greet() // a Greeter bound satisfies a Named bound
}

fn main() {
    let ada = Person { first: "ada" }
    print(introduce(ada))
    print(ada.same(Person { first: "bob" }))
}
```

Output:

```text
<ada> hello, ada
false
```

The implementations are separate blocks, written in any order. A missing one is reported at
the `impl` (`'S' implements 'Greeter' but not its supertrait 'Named'`). Supertraits may not form
a cycle, and a trait may not redeclare a method of one of its supertraits, so `x.name()` on a
bounded value always names exactly one method. Supertraits are a requirement, not an
inheritance of implementations: `impl Greeter for Box where T: Greeter` needs a matching
`impl Named for Box where ...` whose bounds `T: Greeter` satisfies.

### Built-in traits

Five traits describe what built-in operators need. They are satisfied automatically and cannot
be implemented by hand:

| Trait | Enables on `T` | Satisfied by |
|---|---|---|
| `Eq` | `==`, `!=`, `contains`, `index_of` | every type without function values |
| `Ord` (implies `Eq`, `Show`) | `<`, `<=`, `>`, `>=`, `sort()` | `Int`, `Float`, `String` |
| `Num` (implies `Ord`, `Eq`, `Show`) | `+ - * / %`, unary `-`, `abs`, `min`, `max`, `int`, `float` | `Int`, `Float` |
| `Key` (implies `Eq`, `Show`) | use as a map key `[T: V]` | `Int`, `String`, `Bool` |
| `Show` | `print`, `str`, string interpolation | every type except functions |

Bounds combine with `+`: `fn f<T: Ord + Describe>(x: T)`.

The prelude's operator traits `Add`, `Sub`, `Mul`, `Div`, `Rem` and `Neg` are ordinary traits that
you implement by hand; a bound such as `T: Add` lets a generic function use `+` and `+=` on `T`,
and `Int` and `Float` satisfy it with their built-in operators. `Num` remains the bound for code that needs all the numeric
operations of the built-in numbers.

## Rules the checker enforces

- **Bodies are checked once, at the definition**, against the declared bounds. Inside
  `fn f<T>(a: T, b: T)`, `a < b` is an error ("add a bound: T: Ord") even if `f` is never called.
  A call can only fail because its arguments do not satisfy the bounds, and that error is
  reported at the call.
- Every type parameter of a call must be inferable from the arguments or the expected result
  type ("cannot infer type parameter 'T' of 'f'").
- A trait implementation must provide every required method with exactly the declared
  signature (`Self` replaced by the implementing type), and may not add unrelated methods; put
  those in a separate `impl Type` block.
- Trait method names must not collide with fields, existing methods, or built-in methods.
- Instantiation depth is limited (64 nested function instances, 32 levels of nested generic
  types), so polymorphic recursion such as `fn f<T>(x: T) { f([x]) }` is a compile error instead
  of a compiler hang.

## Implementation: definition-checked monomorphization

The checker (`src/sema/checker.cpp`, section "generics") works in two phases:

1. **Abstract checking.** Type parameters are opaque `TK::Param` types that carry their bounds.
   Each generic declaration is checked once with them; operators and method calls on a parameter
   are allowed only when a bound provides them. These templates are never lowered.
2. **Instantiation.** Each use with concrete type arguments creates an instance: a struct or enum
   entry with substituted field and payload types (cached by type arguments), or a fresh copy of
   the function's AST that is checked again with the parameters bound to concrete types. The copy
   is checked quietly (no lints or editor records) and fills in the concrete type information
   both backends need. Instances are processed through a worklist after ordinary functions.

Both backends see only concrete instances, so the bytecode VM and the C++ backend run identical
monomorphic code and backend equivalence is unaffected. Values print with the type's base name
(`Box { value: 1 }`), matching literal syntax.

### Why this design

- **Definition checking (Rust, Swift) rather than instantiation checking (C++ templates).** Rust
  checks generic bodies at the definition against trait bounds, while C++ checks each
  instantiation, which yields errors inside library code at use sites
  ([Effective Rust: generics](https://effective-rust.com/generics.html)). Definition checking
  gives local, teachable errors, the property Kuro values most.
- **Monomorphization rather than dictionary passing.** Go 1.18 implements generics with
  GC-shape stenciling plus runtime dictionaries to bound code size
  ([Go generics implementation](https://go.googlesource.com/proposal/+/master/design/generics-implementation-dictionaries-go1.18.md)),
  and Swift uses witness tables for separately compiled generic code
  ([Swift generics](https://download.swift.org/docs/assets/generics.pdf)). Both exist to support
  separate compilation and ABI stability, which Kuro does not have yet (programs are
  compiled whole). Monomorphization keeps both backends unchanged and fast, at the known cost of
  code size and compile time ([Effective Rust: type system](https://effective-rust.com/use-types-2.html)).
  A dictionary-based fallback can be added later without changing the source language.
- **Re-checking instance copies** instead of substituting types through an already-checked AST
  keeps one source of truth for typing rules: the same checker code that types ordinary functions
  types instances, so instances cannot disagree with non-generic code.

## Inference from context

Type arguments are inferred from the call's arguments and, when the call has an expected type
(a `return`, an annotated `let`, a parameter), from that type first. A bare unit variant of a
generic enum such as `Tree.Leaf` carries no type information of its own, so the checker types it
after the arguments that do:

```kuro
enum Tree<T> {
    Leaf
    Branch(Tree<T>, T, Tree<T>)
}

let t = Tree.Branch(Tree.Leaf, "x", Tree.Leaf)
print(t)
```

Output:

```text
Tree.Branch(Tree.Leaf, "x", Tree.Leaf)
```

## Explicit type arguments

A call can name a generic function's own type parameters in angle brackets, in declaration
order. This is needed when nothing in the arguments mentions a parameter, and it can make a
call easier to read:

```kuro
struct Box<T> {
    value: T
}

impl Box {
    fn map<U>(self, f: fn(T) -> U) -> Box<U> {
        return Box { value: f(self.value) }
    }
}

fn empty<T>() -> [T] {
    return []
}

var ids = empty<Int>() // without <Int>: "cannot infer type parameter 'T'"
ids.push(7)
let b = Box { value: 3 }.map<String>(fn(n: Int) -> String { return "n{n}" })
print(ids)
print(b.value)
```

Output:

```text
[7]
n3
```

A generic function used as a value needs its type arguments, given explicitly or taken from
the expected function type; the value is that instance:

```kuro
fn identity<T>(x: T) -> T {
    return x
}

fn wrap<T>(x: T) -> [T] {
    return [x]
}

let f = identity<Int>
let g: fn(String) -> [String] = wrap // T = String, from the annotation
print(f(3))
print(g("a"))
print([1, 2].map(wrap<Int>))
```

Output:

```text
3
["a"]
[[1], [2]]
```

A generic struct or enum can take its type arguments before the `.` of a variant or a static
method. Without them a bare unit variant needs an annotated binding, and a static method like
`new()` has nothing to infer its parameter from:

```kuro
enum Maybe<T> {
    Nothing
    Just(T)
}

struct Stack<T> {
    items: [T]
}

impl Stack {
    fn new() -> Stack<T> {
        return Stack { items: [] }
    }
}

let none = Maybe<Int>.Nothing // same as: let none: Maybe<Int> = Maybe.Nothing
var s = Stack<String>.new()
s.items.push("a")
print(none == Maybe.Just(3))
print(s.items)
```

Output:

```text
false
["a"]
```

- The count must match the function's own type parameters. A method's owner parameters (the
  `T` of `Box<T>`) always come from the receiver, so `Box.new<Int>(3)` is an error; write `Box<Int>.new(3)`.
- The arguments are then checked against the substituted parameter types, and bounds are
  checked as usual (`largest<Box<Int>>(...)` fails because `Box<Int>` is not `Ord`).
- Type arguments on a non-generic function, a closure, a builtin or a builtin method are an
  error.
- Parsing: after a name, `<` starts type arguments when every argument starts like a type (a
  capitalized name, `[` or `fn`), the list closes with `>` and `(` follows on the same line
  (after a capitalized name, `.` and a name may follow instead: `Maybe<Int>.Nothing`; after a
  function name, `>` may also end the expression: a line break, `)`, `,`, `]` or `}`).
  Otherwise `<` is a comparison. `g(a < B, C > (d))` therefore reads as a call with type
  arguments; write such comparisons with parentheses. Rust avoids the question with `::<>`
  ([Rust reference: paths in expressions](https://doc.rust-lang.org/reference/paths.html#paths-in-expressions));
  C# uses the same token-after-`>` rule as Kuro
  ([C# specification: grammar ambiguities](https://learn.microsoft.com/en-us/dotnet/csharp/language-reference/language-specification/lexical-structure#6252-grammar-ambiguities)).

## Not implemented yet

- Trait objects / dynamic dispatch (`dyn Trait`), generic trait methods,
  associated types.
- Inherent (non-trait) methods on primitive types. (Operator overloading is available through
  the prelude traits `Add`, `Sub`, `Mul`, `Div`, `Rem` and `Neg`; see the language reference.)
- A separate-compilation story (dictionaries or witness tables) for packages.
