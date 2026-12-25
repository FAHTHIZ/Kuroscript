# Kuro language reference — draft

**Status:** Draft grammar for the current `0.2.0-dev` parser. This is a source-derived reference, not yet a frozen compatibility contract. It intentionally documents reserved syntax and parser limits as well as accepted forms. Semantic restrictions (types, generic bounds, mutability, exhaustiveness and visibility) are described in the linked design documents and are not all expressible in this grammar.

The grammar uses EBNF conventions: `*` means zero or more, `+` one or more, `?` optional, and quoted text is a literal token. Some productions are simplified where the parser uses contextual lookahead or semantic validation.

## 1. Source and declarations

```ebnf
source          = { terminator | top_level } EOF ;

top_level       = import_decl
                | function_decl
                | struct_decl
                | enum_decl
                | impl_decl
                | trait_decl
                | const_decl
                | test_decl
                | statement ;

import_decl     = "import" STRING terminator ;

function_decl   = "fn" IDENT [ type_params ] parameters [ "->" type ] block ;
const_decl      = "const" IDENT [ ":" type ] "=" expression terminator ;
test_decl       = "test" STRING block ;

struct_decl     = "struct" IDENT [ type_params ] "{"
                    { field_decl [ "," | terminator ] } "}" ;
field_decl      = IDENT ":" type ;

enum_decl       = "enum" IDENT [ type_params ] "{"
                    { variant_decl [ "," | terminator ] } "}" ;
variant_decl    = IDENT [ "(" [ type_list ] ")" ] ;

impl_decl       = "impl" IDENT [ "for" IDENT ] [ where_clause ]
                  "{" { method_decl } "}" ;
method_decl     = "fn" IDENT [ type_params ] method_parameters
                  [ "->" type ] block ;

trait_decl      = "trait" IDENT [ ":" IDENT { "+" IDENT } ] "{"
                    { trait_method } "}" ;
trait_method    = "fn" IDENT [ type_params ] method_parameters
                  [ "->" type ] ( block | terminator ) ;

type_params     = "<" generic_param { "," generic_param } ">" ;
generic_param   = IDENT [ ":" IDENT { "+" IDENT } ] ;
where_clause    = "where" generic_param { "," generic_param } ;

parameters      = "(" [ parameter_list ] ")" ;
method_parameters
                = "(" [ method_parameter_list ] ")" ;
parameter_list  = parameter { "," parameter } [ "," ] ;
method_parameter_list
                = method_parameter { "," method_parameter } [ "," ] ;
parameter       = [ "var" ] IDENT ":" type ;
method_parameter
                = "self" | "var" "self" | parameter ;

type_list       = type { "," type } [ "," ] ;
```

A `pub` token is recognized but currently emits a warning: declarations are all visible to importers. It does not establish a working visibility boundary. Generic parameters are currently permitted on functions, structs and enums. The `where` form is parsed by impl declarations. Trait method signatures may omit a body. The names after a trait's `:` are its supertraits (user or built-in traits): an `impl` of the trait requires implementations of all of them, and a bound on the trait implies them (see `docs/generics.md`).

## 2. Types

```ebnf
type            = primary_type { "?" } ;
primary_type    = IDENT [ "<" type_list ">" ]
                | "[" type [ ":" type ] "]"
                | "fn" "(" [ type_list ] ")" [ "->" type ]
                | "(" type "," type { "," type } [ "," ] ")"
                | "(" type ")" ;
```

Examples:

```text
Int
String?
[Float]
[String: Int]
Box<Int>
fn(Int, String) -> Bool
fn() -> Void
(Int, String)
```

The syntax for an array and map type is shared: one type in brackets is an array; two types separated by a colon are a map. `T?` wraps a type in an optional. Omitted return types on function types are `Void`. A parenthesized list of two to eight types is a tuple type; `(T)` is just `T`.

## 3. Statements and blocks

```ebnf
block           = "{" { terminator | statement } "}" ;

statement       = let_statement
                | if_statement
                | while_statement
                | for_statement
                | return_statement
                | "break" terminator
                | "continue" terminator
                | block
                | assignment_or_expression ;

let_statement   = ( "let" | "var" ) binding_target [ ":" type ]
                  "=" expression terminator ;
binding_target  = IDENT | tuple_pattern | struct_pattern ;

if_statement    = "if" ( expression | "let" let_test )
                  block [ "else" ( block | if_statement ) ] ;
while_statement = "while" ( expression | "let" let_test ) block ;
let_test        = ( IDENT | pattern ) "=" expression ;
for_statement   = "for" binding_target "in" expression
                  [ ( ".." | "..=" ) expression ] block ;

return_statement
                = "return" [ expression ] terminator ;

assignment_or_expression
                = expression [ assign_op expression ] terminator ;
assign_op       = "=" | "+=" | "-=" | "*=" | "/=" | "%="
                | "&=" | "|=" | "^=" | "<<=" | ">>=" ;
terminator      = ";" | implicit_semicolon ;
```

A `let` binding is immutable and a `var` binding is mutable. Both require an initializer. Assignment targets must be valid places. `var` function parameters are a separate value-result feature: call sites pass `&place`, and closure parameters may not be declared `var`. `if let name = expression` and `while let name = expression` require an optional (`T?`) expression. `if let` runs its block once with `name` bound to the unwrapped value when the expression is not null. `while let` evaluates the expression before every iteration, including after `continue`, and stops when it is null. In both forms `name` is an immutable `T` that is visible only inside the block. Either form also accepts any other pattern in place of the name, such as `if let Ok(v) = parse(s)` or `while let Circle(r) = shapes[i]`: the block runs while the value matches, with the pattern's bindings in scope (see §6). A struct literal on the right needs parentheses, as in every condition.

```kuro
var stack = [1, 2, 3]
var total = 0
while let top = stack.pop() {
    total += top
}
print(total)
```

Output:

```text
6
```

## 4. Expressions and precedence

The parser groups operators from lowest precedence to highest as follows:

| Precedence (low to high) | Operators / form | Associativity |
|---:|---|---|
| 1 | `or` | left |
| 2 | `and` | left |
| 3 | `== !=` | left |
| 4 | `< <= > >=` | left |
| 5 | `??` | right |
| 6 | `\|` | left |
| 7 | `^` | left |
| 8 | `&` | left |
| 9 | `<< >>` | left |
| 10 | `+ -` | left |
| 11 | `* / %` | left |
| 12 | unary `! - ~` | prefix |
| 13 | call, member, index, postfix `?` | left-to-right chaining |

```ebnf
expression      = logical_or ;
logical_or      = logical_and { "or" logical_and } ;
logical_and     = equality { "and" equality } ;
equality        = comparison { ( "==" | "!=" ) comparison } ;
comparison      = coalesce { ( "<" | "<=" | ">" | ">=" ) coalesce } ;
coalesce        = bit_or [ "??" coalesce ] ;
bit_or          = bit_xor { "|" bit_xor } ;
bit_xor         = bit_and { "^" bit_and } ;
bit_and         = shift { "&" shift } ;
shift           = additive { ( "<<" | ">>" ) additive } ;
additive        = multiplicative { ( "+" | "-" ) multiplicative } ;
multiplicative  = unary { ( "*" | "/" | "%" ) unary } ;
unary           = ( "!" | "-" | "~" ) unary | postfix ;
postfix         = primary { call_suffix | member_suffix | index_suffix | "?" } ;
call_suffix     = "(" [ argument_list ] ")" ;
member_suffix   = "." IDENT [ "(" [ argument_list ] ")" ]
                | "." INT ;
index_suffix    = "[" expression "]" ;
argument_list   = argument { "," argument } [ "," ] ;
argument        = [ "&" ] expression ;
```

### Bitwise operators

`&`, `|`, `^`, `~`, `<<` and `>>` work on `Int` only (use `and`, `or` and `!=` for `Bool`). They
bind tighter than comparisons, unlike C, so `x & 1 == 0` means `(x & 1) == 0`. `<<` discards bits
shifted past bit 63 and never reports overflow; `>>` is arithmetic and keeps the sign. A shift
amount outside `0..63` is a runtime error (a compile-time error in constants). `>>` is written as
two adjacent `>` characters, so nested generic arguments such as `Box<Box<Int>>` still close.

```kuro
fn popcount(x: Int) -> Int {
    var n = 0
    var v = x
    while v != 0 {
        v &= v - 1
        n += 1
    }
    return n
}

const MASK = (1 << 8) - 1
print("{0xF0 & MASK} {12 | 3} {12 ^ 10} {~0} {-16 >> 2} {popcount(255)}")
```

Output:

```text
240 15 6 -1 -4 8
```

### Operator overloading

`+`, `-`, `*`, `/`, `%` and unary `-` on a struct, enum or type parameter call a method of the
prelude traits `Add`, `Sub`, `Mul`, `Div`, `Rem` and `Neg`: `a + b` is `a.add(b)`. Implementing
the trait gives a type the operator and its compound assignment (`+=` works on a variable or
field target). Both operands have the same type. `Int` and `Float` satisfy the traits through
their built-in operators (they have no `add` method), so a generic function bounded by `T: Add`
accepts numbers as well as your own types. Comparison and
equality operators are not overloadable; `==` already compares structs field by field.

```kuro
struct Vec2 {
    x: Float
    y: Float
}

impl Add for Vec2 {
    fn add(self, other: Vec2) -> Vec2 {
        return Vec2 { x: self.x + other.x, y: self.y + other.y }
    }
}

impl Neg for Vec2 {
    fn neg(self) -> Vec2 {
        return Vec2 { x: -self.x, y: -self.y }
    }
}

fn sum<T: Add>(xs: [T], zero: T) -> T {
    var total = zero
    for x in xs {
        total += x
    }
    return total
}

let v = sum([Vec2 { x: 1.0, y: 2.0 }, Vec2 { x: 0.5, y: 0.5 }], Vec2 { x: 0.0, y: 0.0 })
let w = -v
print("{v.x} {v.y} {w.x} {sum([1, 2, 3], 0)}")
```

Output:

```text
1.5 2.5 -1.5 6
```

Calls, method calls, field access and indexing can be chained. Logical operators short-circuit. The parser's `??` operator is right-associative. Postfix `?` propagates an `Err` or missing optional from a function that returns the corresponding result/optional type.

## 5. Primary expressions

```ebnf
primary         = INT | FLOAT | STRING | INTERPOLATED_STRING
                | "true" | "false" | "null" | "self" | IDENT
                | "(" expression ")"
                | "(" expression "," expression { "," expression } [ "," ] ")"
                | array_or_map_literal
                | struct_literal
                | lambda
                | match_expression
                | if_expression ;

if_expression   = "if" expression block "else" ( block | if_expression ) ;

array_or_map_literal
                = "[" "]"
                | "[" ":" "]"
                | "[" expression { "," expression } [ "," ] "]"
                | "[" expression ":" expression
                    { "," expression ":" expression } [ "," ] "]" ;

struct_literal  = IDENT "{" IDENT ":" expression
                    { [ "," ] IDENT ":" expression } [ "," ] "}" ;

lambda          = "fn" "(" [ lambda_parameters ] ")"
                  [ "->" type ] ( "=>" expression | block ) ;
lambda_parameters
                = lambda_parameter { "," lambda_parameter } [ "," ] ;
lambda_parameter
                = IDENT [ ":" type ] ;

match_expression
                = "match" expression "{"
                    { pattern [ "if" expression ] "=>" ( expression | block )
                      ( "," | implicit_semicolon ) }
                  "}" ;
```

### Blocks as values

`if` / `else` is an expression when it appears where a value is expected, and a `match` arm may be
a block. Such a block runs its statements in order and its last statement, an expression, is its
value. A trailing `if ... else ...` statement inside a value block is itself the value. A block that
always leaves (`return`, `break`, `continue`, `panic`) has no value and fits any type. Branches
must have the same type; `null` in one branch and `T` in another give `T?`. An `if` used as a value
needs an `else`, and `if let` cannot be used as a value (use `match` with a `null` arm). A `match`
written as a statement runs its block arms only for their effects.

```kuro
fn describe(n: Int) -> String {
    let size = match n {
        0 => "none",
        _ => {
            let digits = str(n).len()
            if digits > 2 { "many digits" } else { "a few digits" }
        },
    }
    return if n < 0 { "negative, " + size } else { size }
}
print(describe(0))
print(describe(-5))
print(describe(1234))
```

Output:

```text
none
negative, a few digits
many digits
```

The empty map literal is `[:]`; the empty array literal is `[]`. Non-empty array and map literals share the bracket syntax and are distinguished by a colon after the first expression. Struct literals use named fields. The parser's struct-literal lookahead is contextual; parentheses, call arguments, indexes and collection literals explicitly permit them.

### Tuples

A tuple groups two to eight values of possibly different types without declaring a struct.
`(a, b)` builds one, `t.0`, `t.1` read its elements (`t.1.0` reaches into a nested tuple), and
tuples compare with `==` when their elements do. `let`, `var` and `for` destructure a tuple
pattern made of names, `_` and nested tuple patterns; `match` accepts any pattern inside one.
The prelude's `enumerate(xs)`, `zip(a, b)` and `entries(m)` return arrays of tuples.

```kuro
fn divmod(a: Int, b: Int) -> (Int, Int) {
    return (a / b, a % b)
}

let (q, r) = divmod(17, 5)
let point = (3, ("label", true))
print("{q} {r} {point.1.0}")

for (i, name) in enumerate(["ada", "grace"]) {
    print("{i}: {name}")
}

let kind = match point {
    (0, _) => "on the axis",
    (x, (_, true)) if x > 0 => "right, visible",
    _ => "other",
}
print(kind)
```

Output:

```text
3 2 label
0: ada
1: grace
right, visible
```

## 6. Patterns

```ebnf
pattern         = single_pattern { "|" single_pattern } ;
single_pattern  = "_"
                | int_literal
                | int_literal ( ".." | "..=" ) int_literal
                | STRING
                | "true"
                | "false"
                | "null"
                | IDENT
                | IDENT "." IDENT
                | IDENT "(" [ pattern_list ] ")"
                | tuple_pattern
                | struct_pattern ;
tuple_pattern   = "(" pattern_list ")" ;
struct_pattern  = IDENT "{" [ field_patterns ] "}" ;
pattern_list    = pattern { "," pattern } [ "," ] ;
field_patterns  = ".."
                | field_pattern { "," field_pattern } [ "," [ ".." ] ] ;
field_pattern   = IDENT [ ":" pattern ] ;
int_literal     = [ "-" ] INT ;
```

`a | b` matches when any alternative matches, tried left to right. Every alternative must bind
the same names with the same types, so `Circle(r) | Square(r) => r` gives the arm one `r`.
`lo..hi` matches an `Int` in `lo` up to but not including `hi`; `lo..=hi` includes `hi`. A range
that matches nothing is an error. Alternatives count toward exhaustiveness, so
`A | B => ..., C => ...` covers an enum with variants `A`, `B` and `C`; ranges never make a
match on `Int` exhaustive, so such a match still needs `_`.

```kuro
enum Shape {
    Circle(Float)
    Square(Float)
    Dot
}

fn size(s: Shape) -> Float {
    return match s {
        Circle(r) | Square(r) => r,
        Dot => 0.0,
    }
}

fn grade(score: Int) -> String {
    return match score {
        90..=100 => "A",
        80..90 => "B",
        0 | 1 => "barely",
        _ => "F",
    }
}

print("{size(Shape.Square(2.5))} {grade(90)} {grade(89)} {grade(1)}")
```

Output:

```text
2.5 A B barely
```

### Struct patterns

`Point { x: 0, y }` matches a `Point` whose `x` is `0` and binds `y`; a field written alone binds a
variable of the same name. Every field must be listed unless the pattern ends with `..`, so adding
a field to a struct points at each pattern that should consider it. Struct patterns nest inside
variant, tuple and other struct patterns, and `let`, `var` and `for` can destructure with them.
As with `if` and `while` conditions, a struct literal used as a `match` subject needs parentheses.

```kuro
struct Point {
    x: Int
    y: Int
}

fn describe(p: Point) -> String {
    return match p {
        Point { x: 0, y: 0 } => "origin",
        Point { x: 0, .. } => "on the y axis",
        Point { x, y } if x == y => "diagonal at {x}",
        _ => "elsewhere",
    }
}

let Point { x, y: height } = Point { x: 2, y: 7 }
print("{describe(Point { x: 0, y: 3 })}, {describe(Point { x: 4, y: 4 })}, {x} {height}")
```

Output:

```text
on the y axis, diagonal at 4, 2 7
```

A bare identifier pattern is a binding unless semantic analysis resolves it as a unit enum variant. A qualified or payload-carrying enum pattern is treated as a variant. The checker, not the parser, determines whether the match is exhaustive and whether arms are unreachable.

## 7. Lexical rules and semicolon insertion

- Identifiers are ASCII letters or underscore followed by ASCII letters, digits or underscore. Non-ASCII characters are currently rejected outside strings and comments.
- Whitespace includes spaces, tabs, carriage returns and line feeds.
- Line comments start with `//`. Block comments use `/* ... */` and may nest.
- Doc comments use `///` and attach to the next declaration/field/variant where supported.
- String escapes currently include `\\n`, `\\r`, `\\t`, `\\0`, `\\"`, `\\\\`, `\\{` and `\\}`. Interpolated strings use `{expression}`.
- Integer literals support decimal and base-prefixed forms recognized by the lexer. Floating-point literals include decimal fractions and exponent notation.
- A newline inserts a semicolon after an identifier, literal, `true`, `false`, `null`, `self`, `return`, `break`, `continue`, closing delimiter, or postfix `?`, unless the current delimiter context suppresses insertion or the next non-comment token begins a dot-method continuation.
- Closing a brace also inserts a semicolon before `}` when the preceding token can end a statement.
- Explicit `;` remains supported. Newlines are not generally statement separators inside parentheses or brackets.

These rules describe the current lexer implementation, including its Go-style automatic semicolon insertion. They should be treated as draft until lexer unit tests cover every edge case.

## 8. Current restrictions and reserved syntax

- Nested named functions are rejected; use a closure expression instead.
- Closure parameters require explicit or inferred parameter syntax supported by the closure parser, but closure parameters cannot be `var`.
- `self` is allowed only as the first parameter of a method in an `impl` block; `var self` marks a mutating method.
- `pub` is reserved but not implemented as visibility.
- The lexer recognizes `&` primarily for `&place` arguments; it is not a general reference operator.
- The current grammar has no `async`, `await`, `defer`, `unsafe`, raw pointer, tuple, slice, set, macro or module visibility syntax.

## 9. What this draft does not specify yet

Grammar alone does not define numeric conversions, overflow behavior, Unicode/grapheme semantics, evaluation order, generic trait coherence, module privacy, ABI, resource cleanup, concurrency or bytecode compatibility. These require normative semantic sections and conformance tests before a stable 1.0 language specification can be declared.

See [language-design.md](language-design.md), [architecture.md](architecture.md), [memory-model.md](memory-model.md), [generics.md](generics.md) and [error-handling.md](error-handling.md).
