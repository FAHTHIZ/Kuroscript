// Deep copies of AST nodes. Generic functions are type checked once against their bounds
// and then instantiated per set of concrete type arguments by checking a fresh copy of the
// declaration (see docs/generics.md).
#include "frontend/ast.hpp"

namespace kuro {

TypeExprP clone_type(const TypeExpr& t) {
    auto c = std::make_unique<TypeExpr>();
    c->kind = t.kind;
    c->name = t.name;
    c->span = t.span;
    for (auto& a : t.args) c->args.push_back(a ? clone_type(*a) : nullptr);
    return c;
}

PatternP clone_pattern(const Pattern& p) {
    auto c = std::make_unique<Pattern>();
    c->kind = p.kind;
    c->name = p.name;
    c->enum_name = p.enum_name;
    c->int_value = p.int_value;
    c->range_hi = p.range_hi;
    c->range_inclusive = p.range_inclusive;
    c->bool_value = p.bool_value;
    c->string_value = p.string_value;
    for (auto& s : p.subpatterns) c->subpatterns.push_back(clone_pattern(*s));
    c->field_names = p.field_names;
    c->has_rest = p.has_rest;
    c->span = p.span;
    c->variant_index = p.variant_index;
    c->slot = p.slot;
    c->type = p.type;
    return c;
}

Block clone_block(const Block& b) {
    Block c;
    for (auto& s : b.stmts) c.stmts.push_back(clone_stmt(*s));
    c.open = b.open;
    c.close = b.close;
    c.yields = b.yields;
    return c;
}

static std::unique_ptr<Block> clone_block_ptr(const std::unique_ptr<Block>& b) {
    return b ? std::make_unique<Block>(clone_block(*b)) : nullptr;
}

ExprP clone_expr(const Expr& e) {
    auto c = std::make_unique<Expr>();
    c->kind = e.kind;
    c->span = e.span;
    c->int_value = e.int_value;
    c->float_value = e.float_value;
    c->bool_value = e.bool_value;
    c->text = e.text;
    c->op = e.op;
    if (e.left) c->left = clone_expr(*e.left);
    if (e.right) c->right = clone_expr(*e.right);
    for (auto& a : e.args) c->args.push_back(a ? clone_expr(*a) : nullptr);
    c->field_names = e.field_names;
    c->field_spans = e.field_spans;
    c->indices = e.indices;
    for (auto& arm : e.arms) {
        MatchArm m;
        if (arm.pattern) m.pattern = clone_pattern(*arm.pattern);
        if (arm.guard) m.guard = clone_expr(*arm.guard);
        if (arm.expr) m.expr = clone_expr(*arm.expr);
        m.block = clone_block_ptr(arm.block);
        m.span = arm.span;
        c->arms.push_back(std::move(m));
    }
    if (e.lambda) c->lambda = clone_fn(*e.lambda);
    c->then_block = clone_block_ptr(e.then_block);
    c->else_block = clone_block_ptr(e.else_block);
    c->type = e.type;
    c->ref = e.ref;
    c->ref_id = e.ref_id;
    c->type_id = e.type_id;
    c->variant = e.variant;
    c->field_index = e.field_index;
    c->place_mutating = e.place_mutating;
    c->by_ref = e.by_ref;
    c->value_unused = e.value_unused;
    for (auto& t : e.type_args) c->type_args.push_back(t ? clone_type(*t) : nullptr);
    c->ref_span = e.ref_span;
    c->temp_slot = e.temp_slot;
    return c;
}

StmtP clone_stmt(const Stmt& s) {
    auto c = std::make_unique<Stmt>();
    c->kind = s.kind;
    c->span = s.span;
    c->mutable_binding = s.mutable_binding;
    c->name = s.name;
    c->name_span = s.name_span;
    if (s.declared_type) c->declared_type = clone_type(*s.declared_type);
    if (s.expr) c->expr = clone_expr(*s.expr);
    if (s.target) c->target = clone_expr(*s.target);
    if (s.range_end) c->range_end = clone_expr(*s.range_end);
    c->range_inclusive = s.range_inclusive;
    c->assign_op = s.assign_op;
    c->body = clone_block(s.body);
    c->else_block = clone_block_ptr(s.else_block);
    if (s.else_if) c->else_if = clone_stmt(*s.else_if);
    if (s.shape) c->shape = clone_pattern(*s.shape);
    c->slot = s.slot;
    c->temp_slot = s.temp_slot;
    c->temp_slot2 = s.temp_slot2;
    c->type = s.type;
    return c;
}

std::unique_ptr<FnDecl> clone_fn(const FnDecl& f) {
    auto c = std::make_unique<FnDecl>();
    c->name = f.name;
    c->name_span = f.name_span;
    c->type_params = f.type_params;
    for (auto& p : f.params) {
        Param q;
        q.name = p.name;
        if (p.type) q.type = clone_type(*p.type);
        q.span = p.span;
        q.slot = p.slot;
        q.is_var = p.is_var;
        c->params.push_back(std::move(q));
    }
    if (f.ret) c->ret = clone_type(*f.ret);
    c->body = clone_block(f.body);
    c->has_self = f.has_self;
    c->self_mutable = f.self_mutable;
    c->has_body = f.has_body;
    c->doc = f.doc;
    c->span = f.span;
    c->index = f.index;
    c->num_slots = f.num_slots;
    c->captures = f.captures;
    return c;
}

} // namespace kuro
