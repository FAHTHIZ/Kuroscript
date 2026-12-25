// Abstract syntax tree. Semantic analysis annotates nodes in place (types and
// resolved symbols) so later stages and tooling share a single tree.
#pragma once

#include "support/diag.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace kuro {

struct Type;
using TypeP = const Type*;

struct TypeExpr;
using TypeExprP = std::unique_ptr<TypeExpr>;
struct TypeExpr {
    enum class Kind { Named, Array, Map, Fn, Optional };
    Kind kind = Kind::Named;
    std::string name;
    std::vector<TypeExprP> args;  // Array: [elem]; Map: [key, value]; Fn: params..., ret; Optional: [inner];
                                  // Named: generic type arguments (Box<Int>)
    Span span;
};

// A generic type parameter with its trait bounds: `T: Ord + Show`. Also used for `where` clauses.
struct GenericParam {
    std::string name;
    Span span;
    std::vector<std::string> bounds;
    std::vector<Span> bound_spans;
};

struct Expr;
using ExprP = std::unique_ptr<Expr>;
struct Stmt;
using StmtP = std::unique_ptr<Stmt>;
// `yields`: set by the checker when the block is used as a value (an `if` expression branch or a
// `match` arm); its last statement is then an expression statement whose value is the block's.
struct Block { std::vector<StmtP> stmts; Span open; Span close; bool yields = false; };

// What an identifier resolved to.
enum class RefKind { None, Local, Capture, Function, Const, Type, Builtin };

struct Pattern;
using PatternP = std::unique_ptr<Pattern>;
struct Pattern {
    // Or: `a | b | c`, alternatives in `subpatterns`. Range: Int `int_value..range_hi` or
    // `int_value..=range_hi`. Struct: `Name { f: p, g, .. }`, field names parallel to
    // `subpatterns`; the checker rewrites them into declaration order with `_` for the rest.
    enum class Kind { Wildcard, Binding, Int, String, Bool, Null, Variant, Or, Range, Tuple, Struct };
    Kind kind = Kind::Wildcard;
    std::string name;            // binding name or variant name
    std::string enum_name;       // optional qualifier: Shape.Circle
    std::int64_t int_value = 0;
    std::int64_t range_hi = 0;
    bool range_inclusive = false;
    bool bool_value = false;
    std::string string_value;
    std::vector<PatternP> subpatterns;
    std::vector<std::string> field_names; // Struct
    bool has_rest = false;                // Struct: ends with `..`
    Span span;
    // semantic annotations
    int variant_index = -1;
    int slot = -1;               // binding slot
    TypeP type = nullptr;
};

struct MatchArm {
    PatternP pattern;
    ExprP guard;                 // optional `if` guard
    ExprP expr;                  // either an expression body...
    std::unique_ptr<Block> block; // ...or a block body
    Span span;
};

struct Param {
    std::string name;
    TypeExprP type;
    Span span;
    int slot = -1;
    bool is_var = false; // `var name: T`: the caller passes `&place` and sees the changes
};

struct FnDecl;

struct Expr {
    enum class Kind {
        Int, Float, String, Interp, Bool, Null, Ident, Unary, Binary, Logical, Coalesce,
        Call, MethodCall, Field, Index, Array, Map, StructLit, Lambda, Match, If, EnumCase,
        Try // postfix '?': propagate an Err / null to the caller
    };
    Kind kind = Kind::Int;
    Span span;

    std::int64_t int_value = 0;
    double float_value = 0;
    bool bool_value = false;
    std::string text;             // string value, identifier, field or method name, op lexeme
    std::string op;               // operator spelling

    ExprP left, right;            // operands / callee / receiver / object
    std::vector<ExprP> args;      // call args, array elements, interpolation parts, map key/values
    std::vector<TypeExprP> type_args; // explicit type arguments: callee `f<Int>(x)` or method `x.m<T>(y)`
    std::vector<std::string> field_names;   // struct literal field names
    std::vector<Span> field_spans;
    std::vector<int> indices;     // struct literal: declaration index of each written field
    std::vector<MatchArm> arms;   // match
    std::unique_ptr<FnDecl> lambda;
    std::unique_ptr<Block> then_block, else_block; // if-expression blocks (value from last expression)

    // semantic annotations
    TypeP type = nullptr;
    RefKind ref = RefKind::None;
    int ref_id = -1;              // slot, function index, const index, builtin id
    int type_id = -1;             // struct / enum index
    int variant = -1;             // enum variant
    int field_index = -1;
    bool place_mutating = false;  // method call mutates its receiver in place
    bool by_ref = false;          // call argument written `&place` (for a `var` parameter)
    Span ref_span;                // span of the `&`
    int temp_slot = -1;           // scratch slot reserved by the checker
    bool value_unused = false;    // a `match` written as a statement (its arms' values are discarded)
};

struct Stmt {
    enum class Kind { Let, Expr, Assign, If, IfLet, While, WhileLet, For, Return, Break, Continue, Block };
    Kind kind = Kind::Expr;
    Span span;

    bool mutable_binding = false; // var vs let
    std::string name;
    Span name_span;
    TypeExprP declared_type;
    ExprP expr;                   // initializer, condition, value, iterable
    ExprP target;                 // assignment place
    ExprP range_end;              // for i in a..b
    bool range_inclusive = false;
    std::string assign_op;        // "=", "+=", ...
    Block body;
    std::unique_ptr<Block> else_block;
    StmtP else_if;                // else if chain
    PatternP shape;               // `let (a, b) = e` / `for (a, b) in e`: the tuple shape the hidden
                                  // variable `name` must have (the bindings are separate lets)

    // semantic annotations
    int slot = -1;
    int temp_slot = -1;
    int temp_slot2 = -1;
    TypeP type = nullptr;
};

struct FnDecl {
    std::string name;
    Span name_span;
    std::vector<GenericParam> type_params;
    std::vector<Param> params;
    TypeExprP ret;
    Block body;
    bool has_self = false;
    bool self_mutable = false;
    bool has_body = true;          // false for required trait method signatures
    std::string doc;
    Span span;
    // semantic annotations
    int index = -1;
    int num_slots = 0;
    struct Capture { int outer_slot; int outer_kind; int inner_slot; std::string name; };
    std::vector<Capture> captures; // for lambdas
};

struct FieldDecl { std::string name; TypeExprP type; Span span; std::string doc; };
struct StructDecl {
    std::string name; Span name_span; std::vector<GenericParam> type_params; std::vector<FieldDecl> fields; std::string doc;
    int index = -1;
};
struct VariantDecl { std::string name; std::vector<TypeExprP> payload; Span span; std::string doc; };
struct EnumDecl {
    std::string name; Span name_span; std::vector<GenericParam> type_params; std::vector<VariantDecl> variants; std::string doc;
    int index = -1;
};
// `impl Type { ... }` or `impl Trait for Type where T: Bound { ... }`.
struct ImplDecl {
    std::string type_name; Span name_span;
    std::string trait_name; Span trait_span;   // empty for inherent impls
    std::vector<GenericParam> where_clauses;
    std::vector<std::unique_ptr<FnDecl>> methods;
};
// `trait Name: Super + Eq { fn required(self) -> T; fn provided(self) -> T { ... } }`
// `supers` are the supertraits: every implementing type must implement them too.
struct TraitDecl {
    std::string name; Span name_span; std::vector<std::unique_ptr<FnDecl>> methods; std::string doc; int index = -1;
    std::vector<std::string> supers; std::vector<Span> super_spans;
};
struct ConstDecl { std::string name; Span name_span; TypeExprP type; ExprP value; std::string doc; int index = -1; };
struct TestDecl { std::string name; Span span; Block body; int index = -1; int num_slots = 0; };
struct ImportDecl { std::string path; Span span; };

struct Module {
    int file = 0;
    std::vector<ImportDecl> imports;
    std::vector<std::unique_ptr<FnDecl>> functions;
    std::vector<std::unique_ptr<StructDecl>> structs;
    std::vector<std::unique_ptr<EnumDecl>> enums;
    std::vector<std::unique_ptr<ImplDecl>> impls;
    std::vector<std::unique_ptr<TraitDecl>> traits;
    std::vector<std::unique_ptr<ConstDecl>> consts;
    std::vector<std::unique_ptr<TestDecl>> tests;
    std::vector<StmtP> statements; // top-level script statements (root module only)
};

// Deep copies used to instantiate generic declarations (semantic annotations are copied too;
// clone declarations before checking them).
TypeExprP clone_type(const TypeExpr& t);
ExprP clone_expr(const Expr& e);
StmtP clone_stmt(const Stmt& s);
Block clone_block(const Block& b);
PatternP clone_pattern(const Pattern& p);
std::unique_ptr<FnDecl> clone_fn(const FnDecl& f);

} // namespace kuro
