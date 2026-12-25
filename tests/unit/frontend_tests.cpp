// Front-end unit tests: each case is a source snippet plus the diagnostics it must
// (or must not) produce. Run by ctest as `kuro_frontend_tests`.
#include "frontend/parser.hpp"
#include "sema/checker.hpp"

#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace kuro;

namespace {

struct Case {
    const char* name;
    const char* source;
    std::vector<const char*> expect; // substrings that must appear in the rendered diagnostics
    bool ok;                         // true: no errors expected
};

std::string run(const std::string& src, bool& had_errors) {
    SourceManager sm;
    const int id = sm.add("test.kuro", src);
    DiagnosticBag diags;
    Program p;
    p.modules.push_back(parse_module(sm.get(id).text, id, diags));
    if (!diags.has_errors()) check_program(p, diags);
    had_errors = diags.has_errors();
    std::ostringstream out;
    render_all(out, sm, diags);
    return out.str();
}

const std::vector<Case> cases = {
    {"well-typed program", R"(
struct Point { x: Float, y: Float }
impl Point {
    fn len(self) -> Float { return sqrt(self.x * self.x + self.y * self.y) }
    fn move_by(var self, dx: Float) { self.x += dx }
}
enum Shape { Circle(Float), Rect(Float, Float), Empty }
fn area(s: Shape) -> Float {
    return match s {
        Circle(r) => 3.14 * r * r,
        Rect(w, h) => w * h,
        Empty => 0.0,
    }
}
var p = Point { x: 3.0, y: 4.0 }
p.move_by(1.0)
print("len = {p.len()} area = {area(Shape.Rect(2.0, 3.0))}")
let doubled = [1, 2, 3].map(fn(x) => x * 2)
print(doubled)
var counts: [String: Int] = [:]
counts["a"] = (counts["a"] ?? 0) + 1
if let n = parse_int("42") { print(n + 1) }
)", {}, true},
    {"non-exhaustive match", R"(
enum Shape { Circle(Float), Rect(Float, Float), Empty }
fn f(s: Shape) -> Int { return match s { Circle(_) => 1 } }
)", {"match is not exhaustive; missing: Rect(_, _), Empty"}, false},
    {"no implicit Int/Float mixing", "let x = 1 + 2.0\nprint(x)\n",
     {"operator '+' cannot be applied to Int and Float", "explicit conversion"}, false},
    {"let is immutable", "let q = 5\nq = 6\n", {"cannot assign to 'q' because it was declared with 'let'"}, false},
    {"unknown name suggestion", "let count = 1\nprint(coutn)\n", {"unknown name 'coutn'", "did you mean 'count'?"}, false},
    {"free function called as a method", "fn twice(xs: [Int]) -> [Int] { return xs + xs }\nlet xs = [1]\nprint(xs.twice())\n",
     {"[Int] has no method named 'twice'", "'twice' is a function, not a method: call it as twice(xs)"}, false},
    {"built-in method used as a field", "let xs = [\"a\"]\nprint(xs.join)\n",
     {"'join' is a method; call it with parentheses", "example: value.join(), where join is fn(separator: String) -> String"}, false},
    {"no implicit truthiness", "let n = 3\nif n { print(n) }\n", {"condition must be Bool, found Int"}, false},
    {"optional must be unwrapped", "let n = parse_int(\"4\")\nprint(n + 1)\n", {"cannot be applied to Int? and Int"}, false},
    {"null needs optional type", "var s: String = null\n", {"expected String, found null"}, false},
    {"missing return", "fn f(x: Int) -> Int {\n    if x > 0 { return 1 }\n}\n", {"must return a value of type Int on every path"}, false},
    {"captured variables are immutable", "var total = 0\nlet add = fn(x: Int) { total += x }\nadd(1)\n",
     {"cannot modify captured variable 'total'"}, false},
    {"mutating method needs var receiver", R"(
struct C { n: Int }
impl C { fn inc(var self) { self.n += 1 } }
let c = C { n: 0 }
c.inc()
)", {"cannot assign to 'c' because it was declared with 'let'"}, false},
    {"if expression", "let x = if true { 1 } else { 2 }\nprint(x)\n", {}, true},
    {"if expression needs else", "let x = if true { 1 }\n", {"needs an 'else' branch"}, false},
    {"if expression branch types", "let x = if true { 1 } else { \"a\" }\n", {"'if' branches have different types: Int and String"}, false},
    {"if expression with null is optional", "let x: Int? = if true { 1 } else { null }\nprint(x ?? 0)\n", {}, true},
    {"if let is not a value", "let x = if let y = parse_int(\"1\") { y } else { 0 }\n", {"'if let' cannot be used as a value"}, false},
    {"value block must end with an expression", "let x = if true { let y = 1 } else { 2 }\n", {"must end with an expression"}, false},
    {"match block arm yields a value", "let x = match 3 {\n    1 => 10,\n    _ => {\n        let y = 2\n        y * 5\n    },\n}\nprint(x)\n", {}, true},
    {"recursive struct through an optional accepted", "struct Node { next: Node? }\n", {}, true},
    {"recursive enum accepted", "enum E { Leaf\n Pair(E, E) }\n", {}, true},
    {"struct that always contains itself rejected", "struct Node { next: Node }\n", {"can never be constructed"}, false},
    {"enum whose every variant recurses rejected", "enum E { A(E)\n B(E, Int) }\n", {"can never be constructed"}, false},
    {"mutually recursive structs without a base rejected", "struct A { b: B }\nstruct B { a: A }\n", {"can never be constructed"}, false},
    {"unused variable warning", "fn f() {\n    let unused = 3\n}\n", {"unused variable 'unused'"}, true},
    {"unreachable match arm", R"(
fn f(b: Bool) -> Int { return match b { _ => 0, true => 1 } }
)", {"unreachable"}, true},
    {"constant evaluation", "const SIZE = 4 * 1024\nconst BAD = 9223372036854775807 + 1\n", {"overflow"}, false},
    {"struct literal fields", "struct P { x: Int, y: Int }\nlet p = P { x: 1 }\nprint(p)\n", {"missing field(s) in 'P' literal: y"}, false},
    {"parser recovers", "let a = (1 +\nlet b = 2\nprint(b)\n", {"parser error: expected an expression"}, false},
    {"closure inference", "let f = fn(a: Int, b: Int) => a * b\nprint(f(2, 3))\nlet g = [1, 2].filter(fn(x) => x > 1)\nprint(g)\n", {}, true},
    {"generic function and struct", R"(
struct Box<T> { value: T }
impl Box { fn get(self) -> T { return self.value } }
fn wrap<T>(x: T) -> Box<T> { return Box { value: x } }
let b = wrap(3)
print(b.get() + 1)
let s: Box<String> = wrap("a")
print(s.get().upper())
)", {}, true},
    {"generic body checked at definition", "fn f<T>(a: T, b: T) -> Bool {\n    return a < b\n}\n",
     {"operator '<' cannot compare T and T", "add a bound: T: Ord"}, false},
    {"bound checked at use", "fn f<T: Num>(a: T) -> T { return a + a }\nprint(f(\"x\"))\n",
     {"'f' requires T: Num, but String does not implement 'Num'"}, false},
    {"trait impl and bound method", R"(
trait Area { fn area(self) -> Float }
struct Sq { s: Float }
impl Area for Sq { fn area(self) -> Float { return self.s * self.s } }
fn twice<T: Area>(x: T) -> Float { return 2.0 * x.area() }
print(twice(Sq { s: 2.0 }))
)", {}, true},
    {"trait impl must be complete", "trait A { fn a(self) -> Int }\nstruct S { x: Int }\nimpl A for S {}\n",
     {"'S' does not implement 'a', required by trait 'A'"}, false},
    {"type argument count", "struct B<T> { v: T }\nlet b: B<Int, Int> = B { v: 1 }\n", {"expects 1 type argument, found 2"}, false},
    {"explicit type arguments", "fn empty<T>() -> [T] { return [] }\nvar xs = empty<Int>()\nxs.push(1)\nprint(xs)\n", {}, true},
    {"explicit type argument count", "fn id<T>(x: T) -> T { return x }\nprint(id<Int, Int>(1))\n", {"'id' takes 1 type argument, but 2 were given"}, false},
    {"explicit type arguments on a plain function", "fn f(x: Int) -> Int { return x }\nprint(f<Int>(1))\n",
     {"type arguments can only be given to a generic function or method, and 'f' is not one"}, false},
    {"explicit type argument checks the arguments", "fn id<T>(x: T) -> T { return x }\nprint(id<String>(1))\n", {"expected String, found Int"}, false},
    {"explicit type argument checks bounds", "struct S { v: Int }\nfn m<T: Ord>(x: T) -> T { return x }\nprint(m<S>(S { v: 1 }))\n", {"requires T: Ord"}, false},
    {"lowercase comparison is not type arguments", "let a = 1\nlet b = 2\nprint(a < b and b > (a))\n", {}, true},
    {"type parameter scoping", "fn f<T>(x: T) -> T { return x }\nlet y: T = 1\n", {"unknown type 'T'"}, false},
    {"var parameter call", "fn bump(var n: Int) { n += 1 }\nvar n = 1\nbump(&n)\nprint(n)\n", {}, true},
    {"var parameter needs &", "fn bump(var n: Int) { n += 1 }\nvar n = 1\nbump(n)\n", {"must be a place written with '&'"}, false},
    {"exclusivity", "fn two(var a: Int, var b: Int) {}\nvar n = 1\ntwo(&n, &n)\n", {"overlapping mutable accesses"}, false},
    {"exclusivity: distinct constant indices", "const K: Int = 2\nfn two(var a: Int, var b: Int) {}\nvar xs = [1, 2, 3]\ntwo(&xs[0], &xs[K])\n", {}, true},
    {"exclusivity: equal constant indices", "const K: Int = 0\nfn two(var a: Int, var b: Int) {}\nvar xs = [1, 2]\ntwo(&xs[0], &xs[K])\n", {"overlapping mutable accesses"}, false},
    {"exclusivity: run-time index", "fn two(var a: Int, var b: Int) {}\nvar xs = [1, 2]\nvar i = 1\ntwo(&xs[0], &xs[i])\n", {"overlapping mutable accesses"}, false},
    {"exclusivity: element and its array", "fn two(var a: [Int], var b: Int) {}\nvar g = [[1]]\ntwo(&g[0], &g[0][0])\n", {"overlapping mutable accesses"}, false},
    {"recovery restores struct literals", "struct P { x: Int }\nwhile var a = 1 {}\nlet p = P { x: 1 }\n",
     {"expected an expression (found 'var')"}, false},
    {"while let", "var xs = [1, 2]\nvar t = 0\nwhile let x = xs.pop() {\n    if x > 5 { break }\n    t += x\n}\nprint(t)\n", {}, true},
    {"while let needs an optional", "let n = 1\nwhile let x = n { print(x) }\n",
     {"'while let' requires an optional value, found Int", "plain 'while' loop"}, false},
    {"while let binding is immutable", "var xs = [1]\nwhile let x = xs.pop() { x = 2 }\n",
     {"cannot assign to 'x' because it was declared with 'let'"}, false},
    {"while let binding is scoped to the body", "var xs = [1]\nwhile let x = xs.pop() {}\nprint(x)\n", {"unknown name 'x'"}, false},
    {"while let needs '='", "var xs = [1]\nwhile let x xs.pop() {}\n", {"expected '=' after 'while let x'"}, false},
    // These cases run without the prelude, so they declare a Result of the prelude's shape.
    {"match arms separated by line breaks", "enum E { A, B }\nfn f(e: E) -> Int {\n    return match e {\n        A => 1\n        B => 2\n    }\n}\nprint(f(E.A))\n", {}, true},
    {"? propagates a Result error", "enum Result<T, E> { Ok(T), Err(E) }\nfn f() -> Result<Int, String> { return Result.Ok(1) }\nfn g() -> Result<Int, String> { return Result.Ok(f()? + 1) }\nprint(g())\n", {}, true},
    {"? needs a matching error type", "enum Result<T, E> { Ok(T), Err(E) }\nfn f() -> Result<Int, String> { return Result.Ok(1) }\nfn g() -> Result<Int, Bool> { return Result.Ok(f()?) }\n",
     {"cannot propagate an error of type String"}, false},
    {"bitwise operators bind tighter than comparisons", "print(5 & 1 == 1)\nprint(1 + 2 << 1)\n", {}, true},
    {">>= is two adjacent tokens", "var x = 64\nx >>= 2\nx <<= 1\nx |= 1\nx &= 7\nx ^= 2\nprint(x)\n", {}, true},
    {"nested generic arguments still close", "struct B<T> { v: T }\nlet b: B<B<Int>> = B { v: B { v: 1 } }\nprint(b.v.v)\n", {}, true},
    {"bitwise operators reject Bool", "print(true & false)\n", {"operator '&' requires Int operands", "use 'and'"}, false},
    {"~ rejects Float", "print(~1.5)\n", {"operator '~' requires Int"}, false},
    {"constant shift out of range", "const X = 1 << 64\n", {"shift amount 64 is out of range 0..63"}, false},
    {"or-pattern shares bindings", "enum S { A(Int), B(Int), C }\nfn f(s: S) -> Int {\n    return match s {\n        A(x) | B(x) => x,\n        C => 0,\n    }\n}\nprint(f(S.B(3)))\n", {}, true},
    {"or-pattern alternatives must bind the same names", "enum S { A(Int), B(Int) }\nfn f(s: S) -> Int {\n    return match s {\n        A(x) | B(_) => 1,\n    }\n}\n", {"this alternative does not bind 'x'"}, false},
    {"or-pattern bindings must agree on type", "enum S { A(Int), B(String) }\nfn f(s: S) -> Int {\n    return match s {\n        A(x) | B(x) => 1,\n    }\n}\n", {"'x' has type String here but Int"}, false},
    {"or-patterns count for exhaustiveness", "enum S { A, B, C }\nfn f(s: S) -> Int {\n    return match s {\n        A | B => 1,\n    }\n}\n", {"missing: C"}, false},
    {"empty range pattern", "fn f(x: Int) -> Int {\n    return match x {\n        5..5 => 1,\n        _ => 0,\n    }\n}\n", {"range pattern matches no values"}, false},
    {"range pattern needs Int", "fn f(x: String) -> Int {\n    return match x {\n        1..=3 => 1,\n        _ => 0,\n    }\n}\n", {"range pattern cannot match a value of type String"}, false},
    {"tuples build, index and destructure", "fn dm(a: Int, b: Int) -> (Int, Int) { return (a / b, a % b) }\nlet (q, r) = dm(7, 2)\nlet t = (1, (\"x\", true))\nprint(\"{q} {r} {t.1.0}\")\nlet m = match t {\n    (0, _) => 0\n    (n, (_, b)) if b => n\n    _ => -1\n}\nprint(m)\n", {}, true},
    {"tuple pattern arity", "let t = (1, 2, 3)\nlet (a, b) = t\n", {"tuple pattern has 2 elements"}, false},
    {"tuple element out of range", "let t = (1, 2)\nprint(t.5)\n", {"has no element 5"}, false},
    {"tuple element type mismatch", "let t: (Int, String) = (1, 2)\n", {"element 1: expected String"}, false},
    {"destructure a non-tuple", "let (a, b) = 3\n", {"cannot destructure a value of type Int as a tuple"}, false},
    {"refutable let pattern", "let (a, 1) = (2, 1)\n", {"only names, '_', tuple and struct patterns can be destructured here"}, false},
    {"struct patterns match and destructure", "struct P { x: Int, y: Int }\nlet P { x, y: h } = P { x: 1, y: 2 }\nlet v = match (P { x: 0, y: 5 }) {\n    P { x: 0, y } => y\n    P { .. } => 0\n}\nprint(\"{x} {h} {v}\")\n", {}, true},
    {"struct pattern must name every field", "struct P { x: Int, y: Int }\nfn f(p: P) -> Int { return match p { P { x } => x } }\n", {"struct pattern does not mention field(s) 'y'", "end the pattern with '..'"}, false},
    {"struct pattern unknown field", "struct P { x: Int }\nfn f(p: P) -> Int { return match p { P { z, .. } => 1 } }\n", {"struct 'P' has no field named 'z'"}, false},
    {"struct pattern of the wrong type", "struct P { x: Int }\nstruct Q { x: Int }\nfn f(p: P) -> Int { return match p { Q { x } => x } }\n", {"struct pattern 'Q' cannot match a value of type P"}, false},
    {"if let and while let take patterns", "enum S { C(Int), D }\nvar xs = [S.C(1), S.D]\nvar i = 0\nwhile let C(n) = xs[i] {\n    i += n\n}\nif let (a, 2) = (1, 2) { print(a) } else { print(0) }\nprint(i)\n", {}, true},
    {"if let pattern of the wrong type", "enum S { C(Int) }\nif let C(r) = 5 {\n    print(r)\n}\n", {"variant pattern 'C' cannot match a value of type Int"}, false},
    {"operators call trait methods", "trait Add { fn add(self, other: Self) -> Self }\nstruct V { x: Int }\nimpl Add for V { fn add(self, other: V) -> V { return V { x: self.x + other.x } } }\nvar v = V { x: 1 }\nv += V { x: 2 }\nprint((v + v).x)\n", {}, true},
    {"operator without an impl", "trait Add { fn add(self, other: Self) -> Self }\nstruct V { x: Int }\nlet v = V { x: 1 } + V { x: 2 }\n", {"operator '+' is not defined for V", "impl Add for V"}, false},
    {"operator on an unbounded type parameter", "fn f<T>(a: T) -> T { return a * a }\n", {"operator '*' is not defined for type parameter 'T'", "add a bound: T: Num for numbers, or T: Mul"}, false},
    {"supertrait methods through a bound", "trait A { fn a(self) -> Int }\ntrait B: A { fn b(self) -> Int { return self.a() + 1 } }\nfn f<T: B>(x: T) -> Int { return x.a() + x.b() }\nfn g<T: A>(x: T) -> Int { return x.a() }\nfn h<T: B>(x: T) -> Int { return g(x) }\n", {}, true},
    {"impl without its supertrait", "trait A { fn a(self) -> Int }\ntrait B: A {}\nstruct S {}\nimpl B for S {}\n", {"'S' implements 'B' but not its supertrait 'A'", "add: impl A for S { ... }"}, false},
    {"impl without a built-in supertrait", "trait A: Eq {}\nstruct S { f: fn() -> Int }\nimpl A for S {}\n", {"'S' implements 'A' but not its supertrait 'Eq'"}, false},
    {"built-in supertrait on Self", "trait A: Eq + Show { fn same(self, o: Self) -> Bool { return self == o } }\nstruct S { n: Int }\nimpl A for S {}\nprint(S { n: 1 }.same(S { n: 1 }))\n", {}, true},
    {"supertrait cycle", "trait A: B {}\ntrait B: A {}\n", {"supertraits form a cycle: A -> B -> A"}, false},
    {"trait as its own supertrait", "trait A: A {}\n", {"trait 'A' cannot be its own supertrait"}, false},
    {"unknown supertrait", "trait A: Nope {}\nstruct S {}\ntrait B: S {}\n", {"unknown trait 'Nope'", "'S' is a type; supertraits name traits"}, false},
    {"supertrait listed twice", "trait A {}\ntrait B: A + A {}\n", {"supertrait 'A' is listed twice"}, false},
    {"method redeclared from a supertrait", "trait A { fn x(self) -> Int }\ntrait B: A { fn x(self) -> Int }\n", {"method 'x' is already declared by supertrait 'A'"}, false},
    {"supertrait syntax error", "trait A: { }\n", {"expected a supertrait name after ':'"}, false},
    {"type arguments on a generic enum", "enum M<T> { N, J(T) }\nlet x: M<Int> = M<Int>.N\nlet y = M<String>.J(\"s\")\nprint(x == M.J(1))\nprint(y)\n", {}, true},
    {"type arguments on a non-generic type", "enum E { A }\nprint(E<Int>.A)\n", {"type 'E' is not generic and takes no type arguments"}, false},
    {"type arguments on an unknown type", "let x = Foo<Int>.bar()\n", {"type arguments before '.' need a generic struct or enum, and 'Foo' is not one"}, false},
    {"type arguments fix the payload type", "enum M<T> { N, J(T) }\nlet x = M<Int>.J(\"s\")\n", {"argument 1 of variant 'M.J': expected Int, found String"}, false},
    {"type arguments are checked against bounds", "enum M<T: Ord> { N }\nstruct S {}\nlet x = M<S>.N\n", {"S does not implement 'Ord'"}, false},
    {"generic function as a value", "fn id<T>(x: T) -> T { return x }\nlet f = id<Int>\nlet g: fn(String) -> String = id\nprint(f(1))\nprint(g(\"a\"))\nprint([1].map(id<Int>))\n", {}, true},
    {"generic function value needs its type", "fn id<T>(x: T) -> T { return x }\nlet f = id\n", {"cannot infer type parameter 'T' of 'id' used as a value", "id<Int>"}, false},
    {"generic function value with wrong type argument count", "fn id<T>(x: T) -> T { return x }\nlet f = id<Int, Int>\n", {"'id' takes 1 type argument, but 2 were given"}, false},
    {"generic function value checks bounds", "fn big<T: Ord>(x: T) -> T { return x }\nstruct S {}\nlet f = big<S>\n", {"'big' requires T: Ord, but S does not implement 'Ord'"}, false},
    {"type arguments on a plain function value", "fn inc(x: Int) -> Int { return x }\nlet f = inc<Int>\n", {"type arguments can only be given to a generic function, and 'inc' is not one"}, false},
    {"generic unit variant infers from sibling payload", "enum T<A> { L, B(T<A>, A, T<A>) }\nlet t = T.B(T.L, 1, T.L)\nprint(t)\n", {}, true},
    {"generic unit variant infers from expected type", "enum T<A> { L, B(T<A>, A, T<A>) }\nfn f(x: Int) -> T<Int> { return T.B(T.L, x, T.L) }\nprint(f(2))\n", {}, true},
};

} // namespace

int main() {
    int failures = 0;
    for (const auto& c : cases) {
        bool had_errors = false;
        const std::string out = run(c.source, had_errors);
        bool pass = had_errors != c.ok;
        for (const char* e : c.expect)
            if (out.find(e) == std::string::npos) pass = false;
        if (!pass) {
            ++failures;
            std::cout << "FAIL: " << c.name << "\n--- diagnostics ---\n" << out << "-------------------\n";
        } else {
            std::cout << "ok:   " << c.name << "\n";
        }
    }
    std::cout << (cases.size() - static_cast<std::size_t>(failures)) << "/" << cases.size() << " front-end tests passed\n";
    return failures == 0 ? 0 : 1;
}
