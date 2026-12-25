#include "backend/codegen.hpp"

#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <stdexcept>

namespace kuro {
namespace {

using bc::Instr;
using bc::Op;

class Codegen {
public:
    Codegen(Program& p, bc::Module& m) : P(p), M(m) {}

    void function(int index) {
        const FnInfo& info = P.fns[static_cast<std::size_t>(index)];
        bc::Function& f = M.functions[static_cast<std::size_t>(index)];
        f.name = info.qualified.empty() ? info.name : info.qualified;
        f.arity = static_cast<std::int32_t>(info.params.size()) + (info.has_self ? 1 : 0);
        f.self_mut = info.self_mut;
        for (std::size_t i = 0; i < info.decl->params.size(); ++i)
            if (info.decl->params[i].is_var) f.var_slots.push_back(info.decl->params[i].slot);
        f.file = info.decl->span.file;
        if (info.is_template) {
            // Generic templates are never called; only their instances are lowered.
            begin(f, std::max<std::int32_t>(f.arity, info.decl->num_slots));
            finish();
            return;
        }
        for (auto& cap : info.decl->captures) f.capture_slots.push_back(cap.inner_slot);
        begin(f, info.decl->num_slots);
        block(info.decl->body);
        finish();
    }

    void entry(int index) {
        bc::Function& f = M.functions[static_cast<std::size_t>(index)];
        f.name = "<script>";
        f.file = P.root().file;
        begin(f, P.main_slots);
        for (auto& s : P.root().statements) stmt(*s);
        if (P.user_main >= 0) {
            // The implicit call is reported at `fn main`, not at the last line compiled before it.
            if (const FnDecl* d = P.fns[static_cast<std::size_t>(P.user_main)].decl) at(d->span);
            emit(Op::Call, P.user_main, 0);
            emit(Op::Pop);
        }
        finish();
    }

    void test(int index, TestDecl& t) {
        bc::Function& f = M.functions[static_cast<std::size_t>(index)];
        f.name = "test \"" + t.name + "\"";
        f.file = t.span.file;
        line_ = t.span.line;
        begin(f, t.num_slots);
        block(t.body);
        finish();
    }

private:
    Program& P;
    bc::Module& M;
    bc::Function* F = nullptr;
    std::int32_t next_temp_ = 0;
    std::int32_t line_ = 0;
    struct Loop { std::vector<std::size_t> breaks, continues; };
    std::vector<Loop> loops_;
    std::map<std::int64_t, std::int32_t> int_consts_;
    std::map<std::uint64_t, std::int32_t> float_consts_;
    std::map<std::string, std::int32_t> string_consts_;

    // ---------------------------------------------------------------- emission helpers
    void begin(bc::Function& f, int slots) {
        F = &f;
        next_temp_ = slots;
        F->num_locals = slots;
        loops_.clear();
    }
    void finish() {
        emit(Op::Null);
        emit(Op::Return);
        F = nullptr;
    }
    std::size_t emit(Op op, std::int32_t a = 0, std::int32_t b = 0, std::int32_t c = 0) {
        F->code.push_back(Instr{op, a, b, c});
        F->lines.push_back(line_);
        return F->code.size() - 1;
    }
    std::size_t here() const { return F->code.size(); }
    void patch(std::size_t at) { F->code[at].a = static_cast<std::int32_t>(here()); }
    std::int32_t temp() {
        const std::int32_t t = next_temp_++;
        if (next_temp_ > F->num_locals) F->num_locals = next_temp_;
        return t;
    }
    void at(const Span& s) { if (s.line > 0) line_ = s.line; }

    std::int32_t const_int(std::int64_t v) {
        auto it = int_consts_.find(v);
        if (it != int_consts_.end()) return it->second;
        bc::Constant c; c.kind = bc::Constant::Kind::Int; c.i = v;
        M.constants.push_back(c);
        return int_consts_[v] = static_cast<std::int32_t>(M.constants.size() - 1);
    }
    std::int32_t const_float(double v) {
        std::uint64_t bits; std::memcpy(&bits, &v, 8);
        auto it = float_consts_.find(bits);
        if (it != float_consts_.end()) return it->second;
        bc::Constant c; c.kind = bc::Constant::Kind::Float; c.f = v;
        M.constants.push_back(c);
        return float_consts_[bits] = static_cast<std::int32_t>(M.constants.size() - 1);
    }
    std::int32_t const_string(const std::string& v) {
        auto it = string_consts_.find(v);
        if (it != string_consts_.end()) return it->second;
        bc::Constant c; c.kind = bc::Constant::Kind::String; c.s = v;
        M.constants.push_back(c);
        return string_consts_[v] = static_cast<std::int32_t>(M.constants.size() - 1);
    }
    void push_int(std::int64_t v) {
        if (v >= std::numeric_limits<std::int32_t>::min() && v <= std::numeric_limits<std::int32_t>::max())
            emit(Op::Int, static_cast<std::int32_t>(v));
        else
            emit(Op::Const, const_int(v));
    }
    void push_const(const ConstValue& v) {
        switch (v.kind) {
            case TK::Int: push_int(v.i); break;
            case TK::Float: emit(Op::Const, const_float(v.f)); break;
            case TK::Bool: emit(v.b ? Op::True : Op::False); break;
            case TK::String: emit(Op::Const, const_string(v.s)); break;
            default: emit(Op::Null); break;
        }
    }

    // ---------------------------------------------------------------- statements
    void block(Block& b) { for (auto& s : b.stmts) stmt(*s); }
    // A block used as a value leaves its last expression on the stack; a block without a value
    // (it always leaves, or its value is unused) leaves a null so every path has the same height.
    void value_block(Block& b) {
        if (!b.yields) { block(b); emit(Op::Null); return; }
        for (std::size_t i = 0; i + 1 < b.stmts.size(); ++i) stmt(*b.stmts[i]);
        at(b.stmts.back()->span);
        expr(*b.stmts.back()->expr);
    }

    void stmt(Stmt& s) {
        at(s.span);
        switch (s.kind) {
            case Stmt::Kind::Let:
                expr(*s.expr);
                emit(Op::Store, s.slot);
                return;
            case Stmt::Kind::Expr:
                expr(*s.expr);
                emit(Op::Pop);
                return;
            case Stmt::Kind::Assign: return assign(s);
            case Stmt::Kind::If: {
                expr(*s.expr);
                const std::size_t to_else = emit(Op::JumpIfFalse);
                block(s.body);
                if (s.else_if || s.else_block) {
                    const std::size_t to_end = emit(Op::Jump);
                    patch(to_else);
                    if (s.else_if) stmt(*s.else_if); else block(*s.else_block);
                    patch(to_end);
                } else {
                    patch(to_else);
                }
                return;
            }
            case Stmt::Kind::IfLet: {
                if (s.shape) {
                    expr(*s.expr);
                    emit(Op::Store, s.slot);
                    std::vector<std::size_t> fails;
                    pattern(*s.shape, s.slot, fails);
                    block(s.body);
                    if (s.else_if || s.else_block) {
                        const std::size_t to_end = emit(Op::Jump);
                        for (auto f : fails) patch(f);
                        if (s.else_if) stmt(*s.else_if); else block(*s.else_block);
                        patch(to_end);
                    } else {
                        for (auto f : fails) patch(f);
                    }
                    return;
                }
                expr(*s.expr);
                emit(Op::Store, s.slot);
                emit(Op::Load, s.slot);
                emit(Op::IsNull);
                const std::size_t to_else = emit(Op::JumpIfTrue);
                block(s.body);
                if (s.else_if || s.else_block) {
                    const std::size_t to_end = emit(Op::Jump);
                    patch(to_else);
                    if (s.else_if) stmt(*s.else_if); else block(*s.else_block);
                    patch(to_end);
                } else {
                    patch(to_else);
                }
                return;
            }
            case Stmt::Kind::While: {
                const std::size_t top = here();
                expr(*s.expr);
                const std::size_t to_end = emit(Op::JumpIfFalse);
                loops_.emplace_back();
                block(s.body);
                emit(Op::Jump, static_cast<std::int32_t>(top));
                patch(to_end);
                end_loop(top);
                return;
            }
            case Stmt::Kind::WhileLet: {
                if (s.shape) {
                    const std::size_t top = here();
                    expr(*s.expr);
                    emit(Op::Store, s.slot);
                    std::vector<std::size_t> fails;
                    pattern(*s.shape, s.slot, fails);
                    loops_.emplace_back();
                    block(s.body);
                    emit(Op::Jump, static_cast<std::int32_t>(top));
                    for (auto f : fails) patch(f);
                    end_loop(top);
                    return;
                }
                const std::size_t top = here();
                expr(*s.expr);
                emit(Op::Store, s.slot);
                emit(Op::Load, s.slot);
                emit(Op::IsNull);
                const std::size_t to_end = emit(Op::JumpIfTrue);
                loops_.emplace_back();
                block(s.body);
                emit(Op::Jump, static_cast<std::int32_t>(top));
                patch(to_end);
                end_loop(top);
                return;
            }
            case Stmt::Kind::For: return for_stmt(s);
            case Stmt::Kind::Return:
                if (s.expr) expr(*s.expr); else emit(Op::Null);
                emit(Op::Return);
                return;
            case Stmt::Kind::Break: loops_.back().breaks.push_back(emit(Op::Jump)); return;
            case Stmt::Kind::Continue: loops_.back().continues.push_back(emit(Op::Jump)); return;
            case Stmt::Kind::Block: block(s.body); return;
        }
    }

    void end_loop(std::size_t continue_target) {
        Loop l = std::move(loops_.back());
        loops_.pop_back();
        for (auto b : l.breaks) patch(b);
        for (auto c : l.continues) F->code[c].a = static_cast<std::int32_t>(continue_target);
    }

    void for_stmt(Stmt& s) {
        const std::int32_t a = s.temp_slot, b = s.temp_slot2;
        if (s.range_end) {
            expr(*s.expr);
            emit(Op::Store, a);
            expr(*s.range_end);
            emit(Op::Store, b);
            const std::size_t top = here();
            if (s.range_inclusive) {
                emit(Op::Load, a); emit(Op::Load, b); emit(Op::LeI);
            } else {
                emit(Op::LtLocals, a, b);
            }
            const std::size_t to_end = emit(Op::JumpIfFalse);
            emit(Op::Load, a);
            emit(Op::Store, s.slot);
            loops_.emplace_back();
            block(s.body);
            const std::size_t cont = here();
            if (s.range_inclusive) {
                // stop before incrementing past the bound so `..=` works up to Int.max
                emit(Op::Load, a); emit(Op::Load, b); emit(Op::EqI);
                loops_.back().breaks.push_back(emit(Op::JumpIfTrue));
            }
            emit(Op::IncLocal, a, 1);
            emit(Op::Jump, static_cast<std::int32_t>(top));
            patch(to_end);
            end_loop(cont);
            return;
        }
        expr(*s.expr);
        TypeP t = s.expr->type;
        if (t && t->kind == TK::Map) emit(Op::CallBuiltin, static_cast<int>(Builtin::MapKeys), 1);
        else if (t && t->kind == TK::String) emit(Op::CallBuiltin, static_cast<int>(Builtin::StrChars), 1);
        emit(Op::Store, a);
        emit(Op::Int, 0);
        emit(Op::Store, b);
        const std::int32_t len = temp();
        emit(Op::Load, a);
        emit(Op::Len);
        emit(Op::Store, len);
        const std::size_t top = here();
        emit(Op::LtLocals, b, len);
        const std::size_t to_end = emit(Op::JumpIfFalse);
        emit(Op::Load, a);
        emit(Op::Load, b);
        emit(Op::Index);
        emit(Op::Store, s.slot);
        loops_.emplace_back();
        block(s.body);
        const std::size_t cont = here();
        emit(Op::IncLocal, b, 1);
        emit(Op::Jump, static_cast<std::int32_t>(top));
        patch(to_end);
        end_loop(cont);
    }

    // Builds a place path for a storage location, evaluating dynamic keys into temporaries
    // (left to right, outermost container first).
    std::int32_t place(Expr& e) {
        bc::Path path;
        build_path(e, path);
        M.paths.push_back(std::move(path));
        return static_cast<std::int32_t>(M.paths.size() - 1);
    }
    void build_path(Expr& e, bc::Path& path) {
        switch (e.kind) {
            case Expr::Kind::Ident: path.root = e.ref_id; return;
            case Expr::Kind::Field:
                build_path(*e.left, path);
                path.steps.push_back({false, e.field_index});
                return;
            case Expr::Kind::Index: {
                build_path(*e.left, path);
                expr(*e.right);
                const std::int32_t t = temp();
                emit(Op::Store, t);
                path.steps.push_back({true, t});
                return;
            }
            default: throw std::logic_error("codegen: not a place");
        }
    }

    static bool is_int(const TypeP& t) { return t && t->kind == TK::Int; }

    Op arith(const std::string& op, TypeP t) {
        const bool f = t && t->kind == TK::Float;
        if (op == "+") return t && t->kind == TK::String ? Op::Concat : f ? Op::AddF : Op::AddI;
        if (op == "-") return f ? Op::SubF : Op::SubI;
        if (op == "*") return f ? Op::MulF : Op::MulI;
        if (op == "/") return f ? Op::DivF : Op::DivI;
        if (op == "&") return Op::BitAnd;
        if (op == "|") return Op::BitOr;
        if (op == "^") return Op::BitXor;
        if (op == "<<") return Op::Shl;
        if (op == ">>") return Op::Shr;
        return f ? Op::ModF : Op::ModI;
    }

    void assign(Stmt& s) {
        Expr& target = *s.target;
        const bool compound = s.assign_op != "=";
        if (target.kind == Expr::Kind::Ident) {
            // `x += k` / `x -= k` on an Int local with a literal becomes one instruction.
            if ((s.assign_op == "+=" || s.assign_op == "-=") && is_int(target.type) &&
                s.expr->kind == Expr::Kind::Int && s.expr->int_value > -(1LL << 30) && s.expr->int_value < (1LL << 30)) {
                const auto k = static_cast<std::int32_t>(s.expr->int_value);
                emit(Op::IncLocal, target.ref_id, s.assign_op == "+=" ? k : -k);
                return;
            }
            if (compound) {
                emit(Op::Load, target.ref_id);
                expr(*s.expr);
                emit(arith(s.assign_op.substr(0, s.assign_op.size() - 1), target.type));
            } else {
                expr(*s.expr);
            }
            emit(Op::Store, target.ref_id);
            return;
        }
        const std::int32_t p = place(target);
        at(s.span);
        if (compound) {
            emit(Op::PlaceGet, p);
            expr(*s.expr);
            emit(arith(s.assign_op.substr(0, s.assign_op.size() - 1), target.type));
        } else {
            expr(*s.expr);
        }
        emit(Op::PlaceSet, p);
    }

    // ---------------------------------------------------------------- expressions
    void expr(Expr& e) {
        at(e.span);
        switch (e.kind) {
            case Expr::Kind::Int: push_int(e.int_value); return;
            case Expr::Kind::Float: emit(Op::Const, const_float(e.float_value)); return;
            case Expr::Kind::String: emit(Op::Const, const_string(e.text)); return;
            case Expr::Kind::Bool: emit(e.bool_value ? Op::True : Op::False); return;
            case Expr::Kind::Null: emit(Op::Null); return;
            case Expr::Kind::Interp: {
                if (e.args.empty()) { emit(Op::Const, const_string("")); return; }
                for (auto& part : e.args) {
                    expr(*part);
                    if (!part->type || part->type->kind != TK::String) emit(Op::ToStr);
                }
                if (e.args.size() > 1) emit(Op::ConcatN, static_cast<std::int32_t>(e.args.size()));
                return;
            }
            case Expr::Kind::Ident:
                switch (e.ref) {
                    case RefKind::Local: emit(Op::Load, e.ref_id); return;
                    case RefKind::Const: push_const(P.consts[static_cast<std::size_t>(e.ref_id)].value); return;
                    case RefKind::Function: emit(Op::MakeClosure, e.ref_id, 0); return;
                    default: throw std::logic_error("codegen: unresolved identifier " + e.text);
                }
            case Expr::Kind::Unary:
                expr(*e.right);
                if (e.op == "!") emit(Op::Not);
                else if (e.op == "~") emit(Op::BitNot);
                else emit(e.type && e.type->kind == TK::Float ? Op::NegF : Op::NegI);
                return;
            case Expr::Kind::Binary: {
                expr(*e.left);
                expr(*e.right);
                const std::string& op = e.op;
                // Comparisons whose operands are statically Int skip the generic dispatch.
                const bool ints = is_int(e.left->type) && is_int(e.right->type);
                if (op == "==") emit(ints ? Op::EqI : Op::Eq);
                else if (op == "!=") emit(ints ? Op::NeI : Op::Ne);
                else if (op == "<") emit(ints ? Op::LtI : Op::Lt);
                else if (op == "<=") emit(ints ? Op::LeI : Op::Le);
                else if (op == ">") emit(ints ? Op::GtI : Op::Gt);
                else if (op == ">=") emit(ints ? Op::GeI : Op::Ge);
                else emit(arith(op, e.type));
                return;
            }
            case Expr::Kind::Logical: {
                expr(*e.left);
                const std::size_t j = emit(e.op == "and" || e.op == "&&" ? Op::JumpIfFalseOrPop : Op::JumpIfTrueOrPop);
                expr(*e.right);
                patch(j);
                return;
            }
            case Expr::Kind::Coalesce: {
                expr(*e.left);
                const std::size_t j = emit(Op::JumpIfNotNullOrPop);
                expr(*e.right);
                patch(j);
                return;
            }
            case Expr::Kind::Try: {
                // Evaluate once into a temp; on Err / null return early, otherwise unwrap.
                expr(*e.left);
                const std::int32_t t = temp();
                emit(Op::Store, t);
                emit(Op::Load, t);
                std::size_t j = 0;
                if (e.variant < 0) {
                    emit(Op::IsNull);
                    j = emit(Op::JumpIfFalse);
                    emit(Op::Null);
                } else {
                    emit(Op::EnumTag); emit(Op::Int, e.variant); emit(Op::Eq);
                    j = emit(Op::JumpIfFalse);
                    emit(Op::Load, t);
                    emit(Op::EnumField, 0);
                    emit(Op::MakeEnum, static_cast<std::int32_t>(enum_type_index(e.type_id)), e.variant, 1);
                }
                emit(Op::Return);
                patch(j);
                emit(Op::Load, t);
                if (e.variant >= 0) emit(Op::EnumField, 0);
                return;
            }
            case Expr::Kind::Call: return call(e);
            case Expr::Kind::MethodCall: return method_call(e);
            case Expr::Kind::EnumCase:
                for (auto& a : e.args) expr(*a);
                emit(Op::MakeEnum, static_cast<std::int32_t>(enum_type_index(e.type_id)), e.variant, static_cast<std::int32_t>(e.args.size()));
                return;
            case Expr::Kind::Field:
                if (e.left->kind == Expr::Kind::Ident && e.left->ref == RefKind::Local) {
                    emit(Op::LoadField, e.left->ref_id, e.field_index);
                    return;
                }
                expr(*e.left);
                emit(Op::GetField, e.field_index);
                return;
            case Expr::Kind::Index:
                if (e.left->kind == Expr::Kind::Ident && e.left->ref == RefKind::Local) {
                    expr(*e.right);
                    at(e.span);
                    emit(Op::IndexLocal, e.left->ref_id);
                    return;
                }
                expr(*e.left);
                expr(*e.right);
                emit(Op::Index);
                return;
            case Expr::Kind::Array:
                for (auto& a : e.args) expr(*a);
                emit(Op::MakeArray, static_cast<std::int32_t>(e.args.size()));
                return;
            case Expr::Kind::Map:
                for (auto& a : e.args) expr(*a);
                emit(Op::MakeMap, static_cast<std::int32_t>(e.args.size() / 2));
                return;
            case Expr::Kind::StructLit: return struct_lit(e);
            case Expr::Kind::Lambda: {
                FnDecl& f = *e.lambda;
                for (auto& cap : f.captures) emit(Op::Load, cap.outer_slot);
                emit(Op::MakeClosure, f.index, static_cast<std::int32_t>(f.captures.size()));
                return;
            }
            case Expr::Kind::Match: return match(e);
            case Expr::Kind::If: {
                expr(*e.left);
                const std::size_t to_else = emit(Op::JumpIfFalse);
                value_block(*e.then_block);
                const std::size_t to_end = emit(Op::Jump);
                patch(to_else);
                value_block(*e.else_block);
                patch(to_end);
                return;
            }
        }
        throw std::logic_error("codegen: unsupported expression");
    }

    void struct_lit(Expr& e) {
        bool in_order = true;
        for (std::size_t i = 0; i < e.indices.size(); ++i)
            if (e.indices[i] != static_cast<int>(i)) in_order = false;
        const auto n = static_cast<std::int32_t>(e.args.size());
        if (in_order) {
            for (auto& a : e.args) expr(*a);
        } else {
            // evaluate in source order, then load in declaration order
            std::vector<std::int32_t> slots(e.args.size());
            for (std::size_t i = 0; i < e.args.size(); ++i) {
                expr(*e.args[i]);
                const std::int32_t t = temp();
                emit(Op::Store, t);
                slots[static_cast<std::size_t>(e.indices[i])] = t;
            }
            for (auto t : slots) emit(Op::Load, t);
        }
        emit(Op::MakeStruct, static_cast<std::int32_t>(struct_type_index(e.type_id)), n);
    }

    static std::size_t struct_type_index(int sid) { return static_cast<std::size_t>(sid); }
    std::size_t enum_type_index(int eid) const { return P.structs.size() + static_cast<std::size_t>(eid); }

    void call(Expr& e) {
        if (e.ref == RefKind::Builtin) {
            for (auto& a : e.args) expr(*a);
            at(e.span);
            emit(Op::CallBuiltin, e.ref_id, static_cast<std::int32_t>(e.args.size()));
            return;
        }
        if (e.ref == RefKind::Function) {
            if (has_refs(e)) return call_with_places(e, nullptr, false);
            for (auto& a : e.args) expr(*a);
            at(e.span);
            emit(Op::Call, e.ref_id, static_cast<std::int32_t>(e.args.size()));
            return;
        }
        expr(*e.left);
        for (auto& a : e.args) expr(*a);
        at(e.span);
        emit(Op::CallValue, static_cast<std::int32_t>(e.args.size()));
    }

    static bool has_refs(const Expr& e) {
        for (auto& a : e.args) if (a->by_ref) return true;
        return false;
    }
    // Value-result passing for `&place` arguments (and a `var self` receiver): evaluate the
    // receiver, every argument and every place's index keys left to right, then move each place
    // out of its storage (so the callee holds the only reference and mutates without copying),
    // call, and store the returned values back. Overlapping places are rejected by the checker.
    void call_with_places(Expr& e, Expr* receiver, bool receiver_place) {
        std::int32_t rp = -1;
        if (receiver) {
            if (receiver_place) rp = place(*receiver);
            else expr(*receiver);
        }
        struct Arg { bool place; std::int32_t id; };
        std::vector<Arg> args;
        for (auto& a : e.args) {
            if (a->by_ref) { args.push_back({true, place(*a)}); continue; }
            expr(*a);
            const std::int32_t t = temp();
            emit(Op::Store, t);
            args.push_back({false, t});
        }
        at(e.span);
        if (rp >= 0) emit(Op::PlaceTake, rp);
        for (auto& a : args) emit(a.place ? Op::PlaceTake : Op::Load, a.id);
        emit(Op::Call, e.ref_id, static_cast<std::int32_t>(e.args.size()) + (receiver ? 1 : 0));
        for (auto it = args.rbegin(); it != args.rend(); ++it)
            if (it->place) emit(Op::PlaceSet, it->id);
        if (rp >= 0) emit(Op::PlaceSet, rp);
    }

    void method_call(Expr& e) {
        const auto argc = static_cast<std::int32_t>(e.args.size());
        if (e.left->ref == RefKind::Type && e.ref != RefKind::Builtin && has_refs(e)) return call_with_places(e, nullptr, false);
        if (e.ref == RefKind::Function && e.left->ref != RefKind::Type && has_refs(e))
            return call_with_places(e, e.left.get(), e.place_mutating);
        if (e.left->ref == RefKind::Type) { // static method
            for (auto& a : e.args) expr(*a);
            at(e.span);
            emit(Op::Call, e.ref_id, argc);
            return;
        }
        if (e.ref == RefKind::Builtin) {
            if (e.place_mutating) {
                const std::int32_t p = place(*e.left);
                for (auto& a : e.args) expr(*a);
                at(e.span);
                emit(Op::PlaceBuiltin, p, e.ref_id, argc);
                return;
            }
            expr(*e.left);
            for (auto& a : e.args) expr(*a);
            at(e.span);
            emit(Op::CallBuiltin, e.ref_id, argc + 1);
            return;
        }
        if (e.place_mutating) {
            // Evaluate the receiver path and the arguments first, then move the receiver out
            // of its storage (so the callee holds the only reference and mutates without
            // copying), call, and write the updated receiver back.
            const std::int32_t p = place(*e.left);
            std::vector<std::int32_t> args;
            for (auto& a : e.args) {
                expr(*a);
                const std::int32_t t = temp();
                emit(Op::Store, t);
                args.push_back(t);
            }
            at(e.span);
            emit(Op::PlaceTake, p);
            for (auto t : args) emit(Op::Load, t);
            emit(Op::Call, e.ref_id, argc + 1);
            emit(Op::PlaceSet, p);
            return;
        }
        expr(*e.left);
        for (auto& a : e.args) expr(*a);
        at(e.span);
        emit(Op::Call, e.ref_id, argc + 1);
    }

    void match(Expr& e) {
        expr(*e.left);
        const std::int32_t scrut = e.temp_slot;
        emit(Op::Store, scrut);
        std::vector<std::size_t> to_end;
        for (auto& arm : e.arms) {
            at(arm.span);
            std::vector<std::size_t> fails;
            pattern(*arm.pattern, scrut, fails);
            if (arm.guard) {
                expr(*arm.guard);
                fails.push_back(emit(Op::JumpIfFalse));
            }
            if (arm.block) {
                value_block(*arm.block);
            } else {
                expr(*arm.expr);
            }
            to_end.push_back(emit(Op::Jump));
            for (auto f : fails) patch(f);
        }
        at(e.span);
        emit(Op::MatchFail);
        for (auto j : to_end) patch(j);
    }

    void pattern(Pattern& p, std::int32_t src, std::vector<std::size_t>& fails) {
        switch (p.kind) {
            case Pattern::Kind::Wildcard: return;
            case Pattern::Kind::Binding:
                emit(Op::Load, src);
                emit(Op::Store, p.slot);
                return;
            case Pattern::Kind::Int:
                emit(Op::Load, src); push_int(p.int_value); emit(Op::Eq);
                fails.push_back(emit(Op::JumpIfFalse));
                return;
            case Pattern::Kind::Tuple: case Pattern::Kind::Struct:
                for (std::size_t i = 0; i < p.subpatterns.size(); ++i) {
                    Pattern& sub = *p.subpatterns[i];
                    if (sub.kind == Pattern::Kind::Wildcard) continue;
                    emit(Op::Load, src);
                    emit(Op::GetField, static_cast<std::int32_t>(i));
                    if (sub.kind == Pattern::Kind::Binding) { emit(Op::Store, sub.slot); continue; }
                    const std::int32_t t = temp();
                    emit(Op::Store, t);
                    pattern(sub, t, fails);
                }
                return;
            case Pattern::Kind::Range:
                emit(Op::Load, src); push_int(p.int_value); emit(Op::GeI);
                fails.push_back(emit(Op::JumpIfFalse));
                emit(Op::Load, src); push_int(p.range_hi); emit(p.range_inclusive ? Op::LeI : Op::LtI);
                fails.push_back(emit(Op::JumpIfFalse));
                return;
            case Pattern::Kind::Or: {
                // Alternatives are tried in order; they store their bindings into shared slots.
                std::vector<std::size_t> matched;
                for (std::size_t a = 0; a < p.subpatterns.size(); ++a) {
                    if (a + 1 == p.subpatterns.size()) { pattern(*p.subpatterns[a], src, fails); break; }
                    std::vector<std::size_t> next;
                    pattern(*p.subpatterns[a], src, next);
                    matched.push_back(emit(Op::Jump));
                    for (auto f : next) patch(f);
                }
                for (auto j : matched) patch(j);
                return;
            }
            case Pattern::Kind::String:
                emit(Op::Load, src); emit(Op::Const, const_string(p.string_value)); emit(Op::Eq);
                fails.push_back(emit(Op::JumpIfFalse));
                return;
            case Pattern::Kind::Bool:
                emit(Op::Load, src);
                fails.push_back(emit(p.bool_value ? Op::JumpIfFalse : Op::JumpIfTrue));
                return;
            case Pattern::Kind::Null:
                emit(Op::Load, src); emit(Op::IsNull);
                fails.push_back(emit(Op::JumpIfFalse));
                return;
            case Pattern::Kind::Variant: {
                emit(Op::Load, src); emit(Op::EnumTag); emit(Op::Int, p.variant_index); emit(Op::Eq);
                fails.push_back(emit(Op::JumpIfFalse));
                for (std::size_t i = 0; i < p.subpatterns.size(); ++i) {
                    Pattern& sub = *p.subpatterns[i];
                    if (sub.kind == Pattern::Kind::Wildcard) continue;
                    emit(Op::Load, src);
                    emit(Op::EnumField, static_cast<std::int32_t>(i));
                    if (sub.kind == Pattern::Kind::Binding) { emit(Op::Store, sub.slot); continue; }
                    const std::int32_t t = temp();
                    emit(Op::Store, t);
                    pattern(sub, t, fails);
                }
                return;
            }
        }
    }
};

} // namespace

bc::Module generate_bytecode(Program& program, const std::vector<std::string>& files) {
    bc::Module m;
    m.files = files;
    if (m.files.empty()) m.files.push_back("<input>");
    for (auto& s : program.structs) {
        bc::TypeInfo t; t.name = s.base.empty() ? s.name : s.base; t.fields = s.field_names;
        m.types.push_back(std::move(t));
    }
    for (auto& e : program.enums) {
        bc::TypeInfo t; t.name = e.base.empty() ? e.name : e.base; t.is_enum = true;
        for (auto& v : e.variants) { t.variants.push_back(v.name); t.payload_counts.push_back(static_cast<std::int32_t>(v.payload.size())); }
        m.types.push_back(std::move(t));
    }
    const std::size_t nfns = program.fns.size();
    m.functions.resize(nfns + 1 + program.tests.size());
    Codegen gen(program, m);
    for (std::size_t i = 0; i < nfns; ++i) gen.function(static_cast<int>(i));
    m.entry = static_cast<std::int32_t>(nfns);
    gen.entry(m.entry);
    for (std::size_t i = 0; i < program.tests.size(); ++i) {
        const auto idx = static_cast<int>(nfns + 1 + i);
        gen.test(idx, *program.tests[i]);
        m.tests.push_back({program.tests[i]->name, idx});
    }
    return m;
}

} // namespace kuro
