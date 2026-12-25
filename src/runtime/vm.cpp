#include "runtime/vm.hpp"

#include "runtime/kuro_core.hpp"
#include "sema/builtins.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>

namespace kuro::rt {

using bc::Op;

void fail(const std::string& message) { throw RuntimeError{"runtime error", message}; }
void bad_bytecode(const char* what) { throw RuntimeError{"runtime error", std::string("invalid bytecode: ") + what}; }

namespace {

std::size_t utf8_length(const std::string& s) {
    std::size_t n = 0;
    for (unsigned char c : s) n += (c & 0xC0) != 0x80;
    return n;
}

// Byte offset of code point `index` (index may equal the length).
std::size_t utf8_offset(const std::string& s, std::size_t index) {
    std::size_t cp = 0;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80) {
            if (cp == index) return i;
            ++cp;
        }
    }
    return s.size();
}

inline const std::string& str_of(const Value& v) {
    if (v.tag() != VT::Str) bad_bytecode("expected a String");
    return v.as<StrObj>()->s;
}
inline std::int64_t int_of(const Value& v) {
    if (v.tag() != VT::Int) bad_bytecode("expected an Int");
    return v.i();
}
inline double float_of(const Value& v) {
    if (v.tag() != VT::Float) bad_bytecode("expected a Float");
    return v.f();
}
inline bool bool_of(const Value& v) {
    if (v.tag() != VT::Bool) bad_bytecode("expected a Bool");
    return v.b();
}
inline ArrObj* arr_of(const Value& v) {
    if (v.tag() != VT::Arr) bad_bytecode("expected an array");
    return v.as<ArrObj>();
}
inline MapObj* map_of(const Value& v) {
    if (v.tag() != VT::Map) bad_bytecode("expected a map");
    return v.as<MapObj>();
}

std::int64_t index_of(const Value& key, std::size_t size) {
    const std::int64_t i = int_of(key);
    if (i < 0 || static_cast<std::uint64_t>(i) >= size)
        fail("index " + std::to_string(i) + " is out of bounds for an array of length " + std::to_string(size));
    return i;
}

std::int64_t add_i(std::int64_t a, std::int64_t b) {
    std::int64_t r;
    if (kr::add_overflow(a, b, &r)) fail("integer overflow in addition");
    return r;
}
std::int64_t sub_i(std::int64_t a, std::int64_t b) {
    std::int64_t r;
    if (kr::sub_overflow(a, b, &r)) fail("integer overflow in subtraction");
    return r;
}
std::int64_t neg_i(std::int64_t a) {
    if (a == std::numeric_limits<std::int64_t>::min()) fail("integer overflow in negation");
    return -a;
}
std::int64_t mul_i(std::int64_t a, std::int64_t b) {
    std::int64_t r;
    if (kr::mul_overflow(a, b, &r)) fail("integer overflow in multiplication");
    return r;
}
std::int64_t div_i(std::int64_t a, std::int64_t b) {
    if (b == 0) fail("division by zero");
    if (b == -1 && a == std::numeric_limits<std::int64_t>::min()) fail("integer overflow in division");
    return a / b;
}
std::int64_t shift_amount(std::int64_t n) {
    if (n < 0 || n > 63) fail("shift amount " + std::to_string(n) + " is out of range 0..63");
    return n;
}
std::int64_t mod_i(std::int64_t a, std::int64_t b) {
    if (b == 0) fail("division by zero in remainder");
    if (b == -1) return 0;
    return a % b;
}

// Three-way comparison for Int, Float or String operands (both of the same kind).
inline bool compare(const Value& a, const Value& b, Op op) {
    if (a.tag() != b.tag()) bad_bytecode("comparison of different types");
    switch (a.tag()) {
        case VT::Int: {
            const auto x = a.i(), y = b.i();
            return op == Op::Lt ? x < y : op == Op::Le ? x <= y : op == Op::Gt ? x > y : x >= y;
        }
        case VT::Float: {
            const auto x = a.f(), y = b.f();
            return op == Op::Lt ? x < y : op == Op::Le ? x <= y : op == Op::Gt ? x > y : x >= y;
        }
        case VT::Str: {
            const int c = a.as<StrObj>()->s.compare(b.as<StrObj>()->s);
            return op == Op::Lt ? c < 0 : op == Op::Le ? c <= 0 : op == Op::Gt ? c > 0 : c >= 0;
        }
        default: bad_bytecode("ordering comparison of unsupported type");
    }
}

std::size_t length(const Value& v) {
    switch (v.tag()) {
        case VT::Str: return utf8_length(v.as<StrObj>()->s);
        case VT::Arr: return v.as<ArrObj>()->v.size();
        case VT::Map: return v.as<MapObj>()->m.size();
        default: bad_bytecode("len() of unsupported type");
    }
}

Value make_array(std::vector<Value> items) {
    auto* a = new ArrObj();
    a->v = std::move(items);
    return Value::adopt(a);
}

Value string_array(const std::vector<std::string>& items) {
    std::vector<Value> out;
    out.reserve(items.size());
    for (auto& s : items) out.push_back(make_str(s));
    return make_array(std::move(out));
}

} // namespace

// ---------------------------------------------------------------- construction
VM::VM(const bc::Module& module, VMOptions options) : M(module), opt_(std::move(options)) {
    // Value is non-trivial C++17 storage: its constructors must run before any slot is read
    // or assigned. Construct the full bounded arrays instead of relying on calloc's zero bits.
    local_storage_ = std::make_unique<Value[]>(opt_.max_locals);
    stack_storage_ = std::make_unique<Value[]>(opt_.max_stack);
    locals_ = local_storage_.get();
    stack_ = stack_storage_.get();
    locals_end_ = locals_ + opt_.max_locals;
    stack_end_ = stack_ + opt_.max_stack;
    sp_ = stack_;
    frames_.reserve(opt_.max_frames + 1);
    for (auto& c : M.constants) {
        switch (c.kind) {
            case bc::Constant::Kind::Int: constants_.push_back(Value::integer(c.i)); break;
            case bc::Constant::Kind::Float: constants_.push_back(Value::number(c.f)); break;
            case bc::Constant::Kind::String: constants_.push_back(make_str(c.s)); break;
        }
    }
    unit_enums_.resize(M.types.size());
    for (std::size_t t = 0; t < M.types.size(); ++t) {
        if (!M.types[t].is_enum) continue;
        for (std::size_t v = 0; v < M.types[t].variants.size(); ++v)
            unit_enums_[t].push_back(Value::adopt(new EnumObj(static_cast<std::int32_t>(t), static_cast<std::int32_t>(v))));
    }
    start_ = std::chrono::steady_clock::now();
}

VM::~VM() {
    // Clear live values before the owning arrays destroy every constructed slot.
    reset();
}

void VM::reset() {
    for (auto& f : frames_)
        for (std::int32_t i = 0; i < f.fn->num_locals; ++i) f.locals[i] = Value();
    while (sp_ > stack_) *--sp_ = Value();
    frames_.clear();
}

// ---------------------------------------------------------------- calls
void VM::push_frame(const bc::Function& fn, std::int32_t argc, const FnObj* closure) {
    Value* base = frames_.empty() ? locals_ : frames_.back().locals + frames_.back().fn->num_locals;
    if (frames_.size() >= opt_.max_frames)
        fail("stack overflow: recursion is deeper than " + std::to_string(opt_.max_frames) + " calls");
    // Compare remaining element counts before forming end pointers. Adding an unchecked
    // frame/stack size to a pointer could itself be undefined when a call exceeds the array.
    if (base > locals_end_ || static_cast<std::size_t>(fn.num_locals) >
                                  static_cast<std::size_t>(locals_end_ - base) ||
        sp_ > stack_end_ || static_cast<std::size_t>(fn.max_stack) + 1 >
                                static_cast<std::size_t>(stack_end_ - sp_))
        fail("stack overflow: out of stack space");
    Value* args = sp_ - argc;
    for (std::int32_t i = 0; i < argc; ++i) base[i] = std::move(args[i]);
    sp_ = args;
    if (closure) {
        if (closure->caps.size() != fn.capture_slots.size()) bad_bytecode("closure capture count");
        for (std::size_t i = 0; i < fn.capture_slots.size(); ++i) base[fn.capture_slots[i]] = closure->caps[i];
    }
    frames_.push_back(Frame{&fn, 0, base, sp_});
}

void VM::run_function(std::int32_t index) {
    push_frame(M.functions[static_cast<std::size_t>(index)], 0, nullptr);
    execute(0);
    *--sp_ = Value();
}

Value VM::invoke(const Value& fnv, const Value* args, std::int32_t argc) {
    if (fnv.tag() != VT::Fn) bad_bytecode("call of a non-function");
    const FnObj* clo = fnv.as<FnObj>();
    if (clo->fn < 0 || static_cast<std::size_t>(clo->fn) >= M.functions.size()) bad_bytecode("function index");
    const bc::Function& fn = M.functions[static_cast<std::size_t>(clo->fn)];
    if (fn.arity != argc) bad_bytecode("closure arity mismatch");
    if (sp_ + argc + 1 > stack_end_) fail("stack overflow: out of stack space");
    Value keep = fnv; // keep captures alive during the call
    for (std::int32_t i = 0; i < argc; ++i) *sp_++ = args[i];
    const std::size_t depth = frames_.size();
    push_frame(fn, argc, keep.as<FnObj>());
    execute(depth);
    Value r = std::move(*--sp_);
    return r;
}

// ---------------------------------------------------------------- places
// Walks `steps` steps of a place path with copy-on-write, returning the addressed storage.
Value* VM::place(std::int32_t path_index, std::size_t steps) {
    const bc::Path& path = M.paths[static_cast<std::size_t>(path_index)];
    Frame& fr = frames_.back();
    Value* v = &fr.locals[path.root];
    for (std::size_t i = 0; i < steps; ++i) {
        const bc::PathStep& s = path.steps[i];
        make_unique(*v);
        if (!s.dynamic) {
            if (v->tag() != VT::Struct) bad_bytecode("field access on a non-struct");
            auto* st = v->as<StructObj>();
            if (static_cast<std::size_t>(s.value) >= st->f.size()) bad_bytecode("field index");
            v = &st->f[static_cast<std::size_t>(s.value)];
        } else {
            if (v->tag() != VT::Arr) bad_bytecode("map entries are not addressable");
            auto* a = v->as<ArrObj>();
            v = &a->v[static_cast<std::size_t>(index_of(fr.locals[s.value], a->v.size()))];
        }
    }
    return v;
}

// ---------------------------------------------------------------- execution
void VM::execute(std::size_t stop) {
    const std::size_t my_base = frames_.size() - 1;
    std::size_t cur = my_base;
    const bc::Instr* code = frames_[cur].fn->code.data();
    Value* L = frames_[cur].locals;
    std::size_t ip = frames_[cur].ip;
    // The stack pointer lives in a register; it is written back to sp_ only where other
    // members (push_frame, builtins, invoke, reset) need it.
    Value* sp = sp_;
    try {
        for (;;) {
            const bc::Instr& in = code[ip++];
            switch (in.op) {
                case Op::Const: *sp++ = constants_[static_cast<std::size_t>(in.a)]; break;
                case Op::Null: *sp++ = Value(); break;
                case Op::True: *sp++ = Value::boolean(true); break;
                case Op::False: *sp++ = Value::boolean(false); break;
                case Op::Int: *sp++ = Value::integer(in.a); break;
                case Op::Load: *sp++ = L[in.a]; break;
                case Op::Store: L[in.a] = std::move(*--sp); break;
                case Op::Pop: { Value dead(std::move(*--sp)); break; }
                case Op::Dup: sp[0] = sp[-1]; ++sp; break;
                case Op::AddI: { const auto r = add_i(int_of(sp[-2]), int_of(sp[-1])); --sp; sp[-1].set_int(r); break; }
                case Op::SubI: { const auto r = sub_i(int_of(sp[-2]), int_of(sp[-1])); --sp; sp[-1].set_int(r); break; }
                case Op::MulI: { const auto r = mul_i(int_of(sp[-2]), int_of(sp[-1])); --sp; sp[-1].set_int(r); break; }
                case Op::DivI: { const auto r = div_i(int_of(sp[-2]), int_of(sp[-1])); --sp; sp[-1].set_int(r); break; }
                case Op::ModI: { const auto r = mod_i(int_of(sp[-2]), int_of(sp[-1])); --sp; sp[-1].set_int(r); break; }
                case Op::NegI: sp[-1].set_int(neg_i(int_of(sp[-1]))); break;
                case Op::BitAnd: { const auto r = int_of(sp[-2]) & int_of(sp[-1]); --sp; sp[-1].set_int(r); break; }
                case Op::BitOr: { const auto r = int_of(sp[-2]) | int_of(sp[-1]); --sp; sp[-1].set_int(r); break; }
                case Op::BitXor: { const auto r = int_of(sp[-2]) ^ int_of(sp[-1]); --sp; sp[-1].set_int(r); break; }
                case Op::BitNot: sp[-1].set_int(~int_of(sp[-1])); break;
                case Op::Shl: { const auto r = kr::shl_bits(int_of(sp[-2]), shift_amount(int_of(sp[-1]))); --sp; sp[-1].set_int(r); break; }
                case Op::Shr: { const auto r = kr::shr_bits(int_of(sp[-2]), shift_amount(int_of(sp[-1]))); --sp; sp[-1].set_int(r); break; }
                case Op::AddF: { const double r = float_of(sp[-2]) + float_of(sp[-1]); --sp; sp[-1] = Value::number(r); break; }
                case Op::SubF: { const double r = float_of(sp[-2]) - float_of(sp[-1]); --sp; sp[-1] = Value::number(r); break; }
                case Op::MulF: { const double r = float_of(sp[-2]) * float_of(sp[-1]); --sp; sp[-1] = Value::number(r); break; }
                case Op::DivF: { const double r = float_of(sp[-2]) / float_of(sp[-1]); --sp; sp[-1] = Value::number(r); break; }
                case Op::ModF: { const double r = std::fmod(float_of(sp[-2]), float_of(sp[-1])); --sp; sp[-1] = Value::number(r); break; }
                case Op::NegF: sp[-1] = Value::number(-float_of(sp[-1])); break;
                case Op::Concat: {
                    std::string s = str_of(sp[-2]);
                    s += str_of(sp[-1]);
                    *--sp = Value();
                    sp[-1] = make_str(std::move(s));
                    break;
                }
                case Op::Eq: case Op::Ne: {
                    const bool r = equal(sp[-2], sp[-1]) == (in.op == Op::Eq);
                    *--sp = Value();
                    sp[-1] = Value::boolean(r);
                    break;
                }
                case Op::Lt: case Op::Le: case Op::Gt: case Op::Ge: {
                    const bool r = compare(sp[-2], sp[-1], in.op);
                    *--sp = Value();
                    sp[-1] = Value::boolean(r);
                    break;
                }
                case Op::Not: sp[-1] = Value::boolean(!bool_of(sp[-1])); break;
                case Op::IsNull: sp[-1] = Value::boolean(sp[-1].is_null()); break;
                case Op::Jump: ip = static_cast<std::size_t>(in.a); break;
                case Op::JumpIfFalse: if (!bool_of(*--sp)) ip = static_cast<std::size_t>(in.a); break;
                case Op::JumpIfTrue: if (bool_of(*--sp)) ip = static_cast<std::size_t>(in.a); break;
                case Op::JumpIfFalseOrPop:
                    if (!bool_of(sp[-1])) ip = static_cast<std::size_t>(in.a); else --sp;
                    break;
                case Op::JumpIfTrueOrPop:
                    if (bool_of(sp[-1])) ip = static_cast<std::size_t>(in.a); else --sp;
                    break;
                case Op::JumpIfNotNullOrPop:
                    if (!sp[-1].is_null()) ip = static_cast<std::size_t>(in.a); else --sp;
                    break;
                case Op::Call: {
                    frames_[cur].ip = ip;
                    const bc::Function& fn = M.functions[static_cast<std::size_t>(in.a)];
                    Value* base = L + frames_[cur].fn->num_locals;
                    if (frames_.size() < opt_.max_frames && base + fn.num_locals <= locals_end_ &&
                        sp + fn.max_stack + 1 <= stack_end_) {
                        // Fast path of push_frame (direct calls never carry captures).
                        Value* args = sp - in.b;
                        for (std::int32_t i = 0; i < in.b; ++i) base[i] = std::move(args[i]);
                        sp = args;
                        frames_.push_back(Frame{&fn, 0, base, sp});
                    } else {
                        sp_ = sp;
                        push_frame(fn, in.b, nullptr); // reports the overflow
                        sp = sp_;
                    }
                    ++cur;
                    code = fn.code.data(); L = base; ip = 0;
                    break;
                }
                case Op::CallValue: {
                    frames_[cur].ip = ip;
                    Value& callee = sp[-in.a - 1];
                    if (callee.tag() != VT::Fn) bad_bytecode("call of a non-function");
                    Value keep = std::move(callee);
                    const FnObj* clo = keep.as<FnObj>();
                    if (clo->fn < 0 || static_cast<std::size_t>(clo->fn) >= M.functions.size()) bad_bytecode("function index");
                    const bc::Function& fn = M.functions[static_cast<std::size_t>(clo->fn)];
                    if (fn.arity != in.a || fn.self_mut || !fn.var_slots.empty()) bad_bytecode("closure arity mismatch");
                    // close the gap left by the callee so arguments sit on top of the caller's stack
                    Value* slot = sp - in.a - 1;
                    for (std::int32_t i = 0; i < in.a; ++i) slot[i] = std::move(slot[i + 1]);
                    --sp;
                    sp_ = sp;
                    push_frame(fn, in.a, clo);
                    sp = sp_;
                    cur = frames_.size() - 1;
                    code = frames_[cur].fn->code.data(); L = frames_[cur].locals; ip = 0;
                    break;
                }
                case Op::CallBuiltin: {
                    frames_[cur].ip = ip;
                    sp_ = sp;
                    Value r = builtin(in.a, sp - in.b, in.b);
                    sp = sp_;
                    for (std::int32_t i = 0; i < in.b; ++i) *--sp = Value();
                    *sp++ = std::move(r);
                    break;
                }
                case Op::Return: {
                    Value r = std::move(*--sp);
                    Frame& fr = frames_[cur];
                    while (sp > fr.stack_base) *--sp = Value();
                    *sp++ = std::move(r);
                    // `var self` and `var` parameters go back to the caller, which stores them
                    // into the places it moved them out of (value-result passing).
                    if (fr.fn->self_mut) *sp++ = std::move(L[0]);
                    for (std::int32_t s : fr.fn->var_slots) *sp++ = std::move(L[s]);
                    for (std::int32_t i = 0; i < fr.fn->num_locals; ++i) L[i] = Value();
                    frames_.pop_back();
                    if (frames_.size() == stop) { sp_ = sp; return; }
                    cur = frames_.size() - 1;
                    code = frames_[cur].fn->code.data(); L = frames_[cur].locals; ip = frames_[cur].ip;
                    break;
                }
                case Op::MakeArray: {
                    auto* a = new ArrObj();
                    Value result = Value::adopt(a);
                    a->v.reserve(static_cast<std::size_t>(in.a));
                    Value* first = sp - in.a;
                    for (std::int32_t i = 0; i < in.a; ++i) a->v.push_back(std::move(first[i]));
                    sp = first;
                    *sp++ = std::move(result);
                    break;
                }
                case Op::MakeMap: {
                    auto* m = new MapObj();
                    Value result = Value::adopt(m);
                    Value* first = sp - 2 * in.a;
                    for (std::int32_t i = 0; i < in.a; ++i) {
                        Value k = std::move(first[2 * i]);
                        if (k.tag() != VT::Int && k.tag() != VT::Str && k.tag() != VT::Bool) bad_bytecode("invalid map key");
                        m->m[std::move(k)] = std::move(first[2 * i + 1]);
                    }
                    sp = first;
                    *sp++ = std::move(result);
                    break;
                }
                case Op::MakeStruct: {
                    auto* s = new StructObj(in.a);
                    Value result = Value::adopt(s);
                    s->f.reserve(static_cast<std::size_t>(in.b));
                    Value* first = sp - in.b;
                    for (std::int32_t i = 0; i < in.b; ++i) s->f.push_back(std::move(first[i]));
                    sp = first;
                    *sp++ = std::move(result);
                    break;
                }
                case Op::MakeEnum: {
                    if (in.c == 0) { *sp++ = unit_enums_[static_cast<std::size_t>(in.a)][static_cast<std::size_t>(in.b)]; break; }
                    auto* e = new EnumObj(in.a, in.b);
                    Value result = Value::adopt(e);
                    Value* first = sp - in.c;
                    for (std::int32_t i = 0; i < in.c; ++i) e->f.push_back(std::move(first[i]));
                    sp = first;
                    *sp++ = std::move(result);
                    break;
                }
                case Op::MakeClosure: {
                    auto* f = new FnObj(in.a);
                    Value result = Value::adopt(f);
                    Value* first = sp - in.b;
                    for (std::int32_t i = 0; i < in.b; ++i) f->caps.push_back(std::move(first[i]));
                    sp = first;
                    *sp++ = std::move(result);
                    break;
                }
                case Op::GetField: {
                    Value& v = sp[-1];
                    if (v.tag() != VT::Struct) bad_bytecode("field access on a non-struct");
                    auto* s = v.as<StructObj>();
                    if (static_cast<std::size_t>(in.a) >= s->f.size()) bad_bytecode("field index");
                    Value r = s->rc == 1 ? std::move(s->f[static_cast<std::size_t>(in.a)]) : s->f[static_cast<std::size_t>(in.a)];
                    v = std::move(r);
                    break;
                }
                case Op::LoadField: {
                    const Value& v = L[in.a];
                    if (v.tag() != VT::Struct) bad_bytecode("field access on a non-struct");
                    auto* s = v.as<StructObj>();
                    if (static_cast<std::size_t>(in.b) >= s->f.size()) bad_bytecode("field index");
                    *sp++ = s->f[static_cast<std::size_t>(in.b)];
                    break;
                }
                case Op::Index: {
                    Value& c = sp[-2];
                    Value r;
                    if (c.tag() == VT::Arr) {
                        auto* a = c.as<ArrObj>();
                        r = a->v[static_cast<std::size_t>(index_of(sp[-1], a->v.size()))];
                    } else if (c.tag() == VT::Map) {
                        auto* m = c.as<MapObj>();
                        auto it = m->m.find(sp[-1]);
                        if (it != m->m.end()) r = it->second;
                    } else {
                        bad_bytecode("indexing an unsupported type");
                    }
                    *--sp = Value();
                    sp[-1] = std::move(r);
                    break;
                }
                case Op::EnumTag:
                    if (sp[-1].tag() != VT::Enum) bad_bytecode("enum tag of a non-enum");
                    sp[-1] = Value::integer(sp[-1].as<EnumObj>()->variant);
                    break;
                case Op::EnumField: {
                    if (sp[-1].tag() != VT::Enum) bad_bytecode("enum payload of a non-enum");
                    auto* e = sp[-1].as<EnumObj>();
                    if (static_cast<std::size_t>(in.a) >= e->f.size()) bad_bytecode("enum payload index");
                    Value r = e->f[static_cast<std::size_t>(in.a)];
                    sp[-1] = std::move(r);
                    break;
                }
                case Op::Len: sp[-1] = Value::integer(static_cast<std::int64_t>(length(sp[-1]))); break;
                case Op::ToStr: {
                    if (sp[-1].tag() == VT::Str) break;
                    sp[-1] = make_str(to_string(sp[-1]));
                    break;
                }
                case Op::ConcatN: {
                    Value* first = sp - in.a;
                    std::size_t total = 0;
                    for (std::int32_t i = 0; i < in.a; ++i) total += str_of(first[i]).size();
                    std::string s;
                    s.reserve(total);
                    for (std::int32_t i = 0; i < in.a; ++i) { s += first[i].as<StrObj>()->s; first[i] = Value(); }
                    sp = first;
                    *sp++ = make_str(std::move(s));
                    break;
                }
                case Op::PlaceGet: {
                    frames_[cur].ip = ip;
                    const auto& path = M.paths[static_cast<std::size_t>(in.a)];
                    *sp++ = *place(in.a, path.steps.size());
                    break;
                }
                case Op::PlaceTake: {
                    frames_[cur].ip = ip;
                    const auto& path = M.paths[static_cast<std::size_t>(in.a)];
                    Value* p = place(in.a, path.steps.size());
                    *sp++ = std::move(*p);
                    break;
                }
                case Op::PlaceSet: {
                    frames_[cur].ip = ip;
                    const auto& path = M.paths[static_cast<std::size_t>(in.a)];
                    if (path.steps.empty()) { L[path.root] = std::move(*--sp); break; }
                    const bc::PathStep& last = path.steps.back();
                    Value* container = place(in.a, path.steps.size() - 1);
                    make_unique(*container);
                    if (!last.dynamic) {
                        if (container->tag() != VT::Struct) bad_bytecode("field store on a non-struct");
                        auto* s = container->as<StructObj>();
                        if (static_cast<std::size_t>(last.value) >= s->f.size()) bad_bytecode("field index");
                        s->f[static_cast<std::size_t>(last.value)] = std::move(*--sp);
                    } else if (container->tag() == VT::Arr) {
                        auto* a = container->as<ArrObj>();
                        a->v[static_cast<std::size_t>(index_of(L[last.value], a->v.size()))] = std::move(*--sp);
                    } else if (container->tag() == VT::Map) {
                        const Value& key = L[last.value];
                        if (key.tag() != VT::Int && key.tag() != VT::Str && key.tag() != VT::Bool) bad_bytecode("invalid map key");
                        container->as<MapObj>()->m[key] = std::move(*--sp);
                    } else {
                        bad_bytecode("store into an unsupported type");
                    }
                    break;
                }
                case Op::PlaceBuiltin: {
                    frames_[cur].ip = ip;
                    const auto& path = M.paths[static_cast<std::size_t>(in.a)];
                    Value* target = place(in.a, path.steps.size());
                    sp_ = sp;
                    Value r = mutating_builtin(in.b, *target, sp - in.c, in.c);
                    sp = sp_;
                    for (std::int32_t i = 0; i < in.c; ++i) *--sp = Value();
                    *sp++ = std::move(r);
                    break;
                }
                case Op::MatchFail: fail("no match arm matched the value");
                case Op::IncLocal: L[in.a].set_int(add_i(int_of(L[in.a]), in.b)); break;
                case Op::LtLocals: *sp++ = Value::boolean(int_of(L[in.a]) < int_of(L[in.b])); break;
#define KURO_CMP_I(name, OP)                                                        \
                case Op::name: {                                                    \
                    const bool r = int_of(sp[-2]) OP int_of(sp[-1]);                \
                    --sp; sp[-1] = Value::boolean(r);                               \
                    break;                                                          \
                }
                KURO_CMP_I(EqI, ==) KURO_CMP_I(NeI, !=) KURO_CMP_I(LtI, <)
                KURO_CMP_I(LeI, <=) KURO_CMP_I(GtI, >) KURO_CMP_I(GeI, >=)
#undef KURO_CMP_I
                case Op::IndexLocal: {
                    Value& c = L[in.a];
                    if (c.tag() == VT::Arr) {
                        const auto& v = c.as<ArrObj>()->v;
                        sp[-1] = v[static_cast<std::size_t>(index_of(sp[-1], v.size()))];
                    } else if (c.tag() == VT::Map) {
                        auto* m = c.as<MapObj>();
                        auto it = m->m.find(sp[-1]);
                        Value r;
                        if (it != m->m.end()) r = it->second;
                        sp[-1] = std::move(r);
                    } else {
                        bad_bytecode("indexing an unsupported type");
                    }
                    break;
                }
                case Op::Count: bad_bytecode("opcode");
            }
        }
    } catch (...) {
        frames_[cur].ip = ip;
        // Slots between the two pointers are either live or moved-from nulls; keeping the
        // higher one lets reset() release every live value.
        if (sp > sp_) sp_ = sp;
        throw;
    }
}

// ---------------------------------------------------------------- values
bool VM::equal(const Value& a, const Value& b) const {
    if (a.tag() != b.tag()) return false;
    switch (a.tag()) {
        case VT::Null: return true;
        case VT::Int: return a.i() == b.i();
        case VT::Float: return a.f() == b.f();
        case VT::Bool: return a.b() == b.b();
        case VT::Str: return a.obj() == b.obj() || a.as<StrObj>()->s == b.as<StrObj>()->s;
        case VT::Arr: {
            if (a.obj() == b.obj()) return true;
            const auto& x = a.as<ArrObj>()->v; const auto& y = b.as<ArrObj>()->v;
            if (x.size() != y.size()) return false;
            for (std::size_t i = 0; i < x.size(); ++i) if (!equal(x[i], y[i])) return false;
            return true;
        }
        case VT::Map: {
            if (a.obj() == b.obj()) return true;
            const auto& x = a.as<MapObj>()->m; const auto& y = b.as<MapObj>()->m;
            if (x.size() != y.size()) return false;
            for (auto i = x.begin(), j = y.begin(); i != x.end(); ++i, ++j)
                if (!equal(i->first, j->first) || !equal(i->second, j->second)) return false;
            return true;
        }
        case VT::Struct: {
            if (a.obj() == b.obj()) return true;
            const auto& x = a.as<StructObj>()->f; const auto& y = b.as<StructObj>()->f;
            if (x.size() != y.size()) return false;
            for (std::size_t i = 0; i < x.size(); ++i) if (!equal(x[i], y[i])) return false;
            return true;
        }
        case VT::Enum: {
            if (a.obj() == b.obj()) return true;
            const auto* x = a.as<EnumObj>(); const auto* y = b.as<EnumObj>();
            if (x->variant != y->variant || x->f.size() != y->f.size()) return false;
            for (std::size_t i = 0; i < x->f.size(); ++i) if (!equal(x->f[i], y->f[i])) return false;
            return true;
        }
        case VT::Fn: return a.obj() == b.obj();
    }
    return false;
}

void VM::append_string(std::string& out, const Value& v, bool nested) const {
    switch (v.tag()) {
        case VT::Null: out += "null"; return;
        case VT::Int: out += std::to_string(v.i()); return;
        case VT::Float: out += kr::format_float(v.f()); return;
        case VT::Bool: out += v.b() ? "true" : "false"; return;
        case VT::Str: out += nested ? kr::quote(v.as<StrObj>()->s) : v.as<StrObj>()->s; return;
        case VT::Arr: {
            out += '[';
            const auto& items = v.as<ArrObj>()->v;
            for (std::size_t i = 0; i < items.size(); ++i) { if (i) out += ", "; append_string(out, items[i], true); }
            out += ']';
            return;
        }
        case VT::Map: {
            const auto& m = v.as<MapObj>()->m;
            if (m.empty()) { out += "[:]"; return; }
            out += '[';
            bool first = true;
            for (auto& [k, val] : m) {
                if (!first) out += ", ";
                first = false;
                append_string(out, k, true);
                out += ": ";
                append_string(out, val, true);
            }
            out += ']';
            return;
        }
        case VT::Struct: {
            const auto* s = v.as<StructObj>();
            const auto& t = M.types[static_cast<std::size_t>(s->type)];
            if (t.name.rfind("#Tuple", 0) == 0) {
                out += '(';
                for (std::size_t i = 0; i < s->f.size(); ++i) {
                    if (i) out += ", ";
                    append_string(out, s->f[i], true);
                }
                out += ')';
                return;
            }
            out += t.name;
            out += " { ";
            for (std::size_t i = 0; i < s->f.size(); ++i) {
                if (i) out += ", ";
                out += i < t.fields.size() ? t.fields[i] : "?";
                out += ": ";
                append_string(out, s->f[i], true);
            }
            out += s->f.empty() ? "}" : " }";
            return;
        }
        case VT::Enum: {
            const auto* e = v.as<EnumObj>();
            const auto& t = M.types[static_cast<std::size_t>(e->type)];
            out += t.name;
            out += '.';
            out += t.variants[static_cast<std::size_t>(e->variant)];
            if (!e->f.empty()) {
                out += '(';
                for (std::size_t i = 0; i < e->f.size(); ++i) { if (i) out += ", "; append_string(out, e->f[i], true); }
                out += ')';
            }
            return;
        }
        case VT::Fn: out += "<fn " + M.functions[static_cast<std::size_t>(v.as<FnObj>()->fn)].name + ">"; return;
    }
}

std::string VM::to_string(const Value& v, bool nested) const {
    std::string out;
    append_string(out, v, nested);
    return out;
}

// ---------------------------------------------------------------- builtins
Value VM::builtin(std::int32_t id, Value* a, std::int32_t argc) {
    const auto b = static_cast<Builtin>(id);
    auto need = [&](std::int32_t n) { if (argc != n) bad_bytecode("builtin argument count"); };
    switch (b) {
        case Builtin::Print: case Builtin::Eprint: {
            need(1);
            std::string s = to_string(a[0]);
            s += '\n';
            emit(b == Builtin::Eprint, s);
            return Value();
        }
        case Builtin::Len: need(1); return Value::integer(static_cast<std::int64_t>(length(a[0])));
        case Builtin::Str: need(1); return a[0].tag() == VT::Str ? a[0] : make_str(to_string(a[0]));
        case Builtin::ToInt: {
            need(1);
            if (a[0].tag() == VT::Int) return a[0];
            const double f = float_of(a[0]);
            if (!(f >= -9223372036854775808.0 && f < 9223372036854775808.0))
                fail("cannot convert " + kr::format_float(f) + " to Int");
            return Value::integer(static_cast<std::int64_t>(f));
        }
        case Builtin::ToFloat:
            need(1);
            if (a[0].tag() == VT::Float) return a[0];
            return Value::number(static_cast<double>(int_of(a[0])));
        case Builtin::ParseInt: { need(1); std::int64_t v; if (kr::parse_int(str_of(a[0]), &v)) return Value::integer(v); return Value(); }
        case Builtin::ParseFloat: { need(1); double v; if (kr::parse_float(str_of(a[0]), &v)) return Value::number(v); return Value(); }
        case Builtin::Sqrt: need(1); return Value::number(std::sqrt(float_of(a[0])));
        case Builtin::Floor: need(1); return Value::number(std::floor(float_of(a[0])));
        case Builtin::Ceil: need(1); return Value::number(std::ceil(float_of(a[0])));
        case Builtin::Round: need(1); return Value::number(std::round(float_of(a[0])));
        case Builtin::Sin: need(1); return Value::number(std::sin(float_of(a[0])));
        case Builtin::Cos: need(1); return Value::number(std::cos(float_of(a[0])));
        case Builtin::Pow: need(2); return Value::number(std::pow(float_of(a[0]), float_of(a[1])));
        case Builtin::Abs:
            need(1);
            if (a[0].tag() == VT::Int) {
                if (a[0].i() == std::numeric_limits<std::int64_t>::min()) fail("integer overflow in abs()");
                return Value::integer(a[0].i() < 0 ? -a[0].i() : a[0].i());
            }
            return Value::number(std::fabs(float_of(a[0])));
        case Builtin::Min: case Builtin::Max: {
            need(2);
            const bool less = compare(a[0], a[1], Op::Lt);
            return (b == Builtin::Min) == less ? a[0] : a[1];
        }
        case Builtin::Assert:
            if (argc != 1 && argc != 2) bad_bytecode("builtin argument count");
            if (!bool_of(a[0])) throw RuntimeError{"assertion failed", argc == 2 ? str_of(a[1]) : std::string("condition was false")};
            return Value();
        case Builtin::Panic: need(1); throw RuntimeError{"panic", str_of(a[0])};
        case Builtin::Exit: {
            need(1);
            const std::int64_t code = int_of(a[0]);
            throw ExitRequest{static_cast<int>(code < 0 || code > 255 ? 1 : code)};
        }
        case Builtin::Input: {
            need(0);
            if (ReplayLog* r = opt_.replay) {
                if (r->input_cursor < r->inputs.size()) {
                    const std::size_t k = r->input_cursor++;
                    return r->input_eof[k] ? Value() : make_str(r->inputs[k]);
                }
                r->flush_new(); // show the output so far before blocking on a fresh line
            }
            std::fflush(stdout);
            std::string line;
            int c;
            bool any = false;
            while ((c = std::fgetc(stdin)) != EOF) {
                any = true;
                if (c == '\n') break;
                line.push_back(static_cast<char>(c));
            }
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (ReplayLog* r = opt_.replay) {
                r->inputs.push_back(line);
                r->input_eof.push_back(!any);
                ++r->input_cursor;
            }
            if (!any) return Value();
            return make_str(std::move(line));
        }
        case Builtin::ReadFile: {
            need(1);
            std::ifstream in(str_of(a[0]), std::ios::binary);
            if (!in) return Value();
            std::ostringstream ss;
            ss << in.rdbuf();
            return make_str(ss.str());
        }
        case Builtin::WriteFile: {
            need(2);
            if (ReplayLog* r = opt_.replay) {
                if (r->write_cursor < r->writes.size()) return Value::boolean(r->writes[r->write_cursor++]);
                std::ofstream out(str_of(a[0]), std::ios::binary);
                const std::string& s = str_of(a[1]);
                if (out) out.write(s.data(), static_cast<std::streamsize>(s.size()));
                const bool ok = static_cast<bool>(out);
                r->writes.push_back(ok);
                ++r->write_cursor;
                return Value::boolean(ok);
            }
            std::ofstream out(str_of(a[0]), std::ios::binary);
            if (!out) return Value::boolean(false);
            const std::string& s = str_of(a[1]);
            out.write(s.data(), static_cast<std::streamsize>(s.size()));
            return Value::boolean(static_cast<bool>(out));
        }
        case Builtin::Args: need(0); return string_array(opt_.args);
        case Builtin::Clock: {
            need(0);
            const auto d = std::chrono::steady_clock::now() - start_;
            return Value::number(std::chrono::duration<double>(d).count());
        }
        case Builtin::Env: {
            need(1);
            const char* v = std::getenv(str_of(a[0]).c_str());
            return v ? make_str(v) : Value();
        }
        // ---- String methods
        case Builtin::StrLen: need(1); return Value::integer(static_cast<std::int64_t>(utf8_length(str_of(a[0]))));
        case Builtin::StrContains: need(2); return Value::boolean(str_of(a[0]).find(str_of(a[1])) != std::string::npos);
        case Builtin::StrStartsWith: {
            need(2);
            const auto& s = str_of(a[0]); const auto& p = str_of(a[1]);
            return Value::boolean(s.size() >= p.size() && s.compare(0, p.size(), p) == 0);
        }
        case Builtin::StrEndsWith: {
            need(2);
            const auto& s = str_of(a[0]); const auto& p = str_of(a[1]);
            return Value::boolean(s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0);
        }
        case Builtin::StrFind: {
            need(2);
            const auto& s = str_of(a[0]);
            const auto pos = s.find(str_of(a[1]));
            if (pos == std::string::npos) return Value();
            return Value::integer(static_cast<std::int64_t>(utf8_length(s.substr(0, pos))));
        }
        case Builtin::StrSlice: {
            need(3);
            const auto& s = str_of(a[0]);
            const std::int64_t start = int_of(a[1]), end = int_of(a[2]);
            const auto n = static_cast<std::int64_t>(utf8_length(s));
            if (start < 0 || end < start || end > n)
                fail("slice " + std::to_string(start) + ".." + std::to_string(end) + " is out of bounds for a string of length " + std::to_string(n));
            const std::size_t bs = utf8_offset(s, static_cast<std::size_t>(start));
            const std::size_t be = utf8_offset(s, static_cast<std::size_t>(end));
            return make_str(s.substr(bs, be - bs));
        }
        case Builtin::StrSplit: need(2); return string_array(kr::split(str_of(a[0]), str_of(a[1])));
        case Builtin::StrTrim: need(1); return make_str(kr::trim(str_of(a[0])));
        case Builtin::StrUpper: need(1); return make_str(kr::ascii_case(str_of(a[0]), true));
        case Builtin::StrLower: need(1); return make_str(kr::ascii_case(str_of(a[0]), false));
        case Builtin::StrReplace: need(3); return make_str(kr::replace_all(str_of(a[0]), str_of(a[1]), str_of(a[2])));
        case Builtin::StrChars: need(1); return string_array(kr::utf8_chars(str_of(a[0])));
        case Builtin::StrRepeat: {
            need(2);
            const auto& s = str_of(a[0]);
            const std::int64_t n = int_of(a[1]);
            if (n < 0) fail("repeat count must not be negative");
            if (!s.empty() && static_cast<std::uint64_t>(n) > (1ull << 30) / s.size()) fail("repeated string would be too large");
            std::string out;
            out.reserve(s.size() * static_cast<std::size_t>(n));
            for (std::int64_t i = 0; i < n; ++i) out += s;
            return make_str(std::move(out));
        }
        // ---- Array methods (non-mutating)
        case Builtin::ArrLen: need(1); return Value::integer(static_cast<std::int64_t>(arr_of(a[0])->v.size()));
        case Builtin::ArrContains: case Builtin::ArrIndexOf: {
            need(2);
            const auto& v = arr_of(a[0])->v;
            for (std::size_t i = 0; i < v.size(); ++i)
                if (equal(v[i], a[1])) return b == Builtin::ArrContains ? Value::boolean(true) : Value::integer(static_cast<std::int64_t>(i));
            return b == Builtin::ArrContains ? Value::boolean(false) : Value();
        }
        case Builtin::ArrSlice: {
            need(3);
            const auto& v = arr_of(a[0])->v;
            const std::int64_t start = int_of(a[1]), end = int_of(a[2]);
            const auto n = static_cast<std::int64_t>(v.size());
            if (start < 0 || end < start || end > n)
                fail("slice " + std::to_string(start) + ".." + std::to_string(end) + " is out of bounds for an array of length " + std::to_string(n));
            return make_array(std::vector<Value>(v.begin() + start, v.begin() + end));
        }
        case Builtin::ArrReversed: {
            need(1);
            const auto& v = arr_of(a[0])->v;
            return make_array(std::vector<Value>(v.rbegin(), v.rend()));
        }
        case Builtin::ArrJoin: {
            need(2);
            const auto& v = arr_of(a[0])->v;
            const auto& sep = str_of(a[1]);
            std::string out;
            for (std::size_t i = 0; i < v.size(); ++i) { if (i) out += sep; out += str_of(v[i]); }
            return make_str(std::move(out));
        }
        case Builtin::ArrFirst: { need(1); const auto& v = arr_of(a[0])->v; return v.empty() ? Value() : v.front(); }
        case Builtin::ArrLast: { need(1); const auto& v = arr_of(a[0])->v; return v.empty() ? Value() : v.back(); }
        case Builtin::ArrMap: case Builtin::ArrFilter: {
            need(2);
            Value src = a[0]; // keep the array alive while closures run
            Value fn = a[1];
            const auto& v = arr_of(src)->v;
            std::vector<Value> out;
            out.reserve(b == Builtin::ArrMap ? v.size() : 0);
            for (std::size_t i = 0; i < v.size(); ++i) {
                Value r = invoke(fn, &v[i], 1);
                if (b == Builtin::ArrMap) out.push_back(std::move(r));
                else if (bool_of(r)) out.push_back(v[i]);
            }
            return make_array(std::move(out));
        }
        // ---- Map methods (non-mutating)
        case Builtin::MapLen: need(1); return Value::integer(static_cast<std::int64_t>(map_of(a[0])->m.size()));
        case Builtin::MapGet: {
            need(2);
            const auto& m = map_of(a[0])->m;
            auto it = m.find(a[1]);
            return it == m.end() ? Value() : it->second;
        }
        case Builtin::MapContains: need(2); return Value::boolean(map_of(a[0])->m.count(a[1]) != 0);
        case Builtin::MapKeys: case Builtin::MapValues: {
            need(1);
            std::vector<Value> out;
            for (auto& [k, v] : map_of(a[0])->m) out.push_back(b == Builtin::MapKeys ? k : v);
            return make_array(std::move(out));
        }
        default:
            if (builtin_mutates(b)) {
                // a mutating method called on a temporary value: operate on a copy
                Value tmp = a[0];
                return mutating_builtin(id, tmp, a + 1, argc - 1);
            }
            bad_bytecode("unknown builtin");
    }
}

Value VM::mutating_builtin(std::int32_t id, Value& target, Value* a, std::int32_t argc) {
    const auto b = static_cast<Builtin>(id);
    auto need = [&](std::int32_t n) { if (argc != n) bad_bytecode("builtin argument count"); };
    if (b == Builtin::MapRemove) {
        need(1);
        map_of(target);
        make_unique(target);
        auto& m = target.as<MapObj>()->m;
        auto it = m.find(a[0]);
        if (it == m.end()) return Value();
        Value r = std::move(it->second);
        m.erase(it);
        return r;
    }
    arr_of(target);
    make_unique(target);
    auto& v = target.as<ArrObj>()->v;
    switch (b) {
        case Builtin::ArrPush: need(1); v.push_back(std::move(a[0])); return Value();
        case Builtin::ArrPop: {
            need(0);
            if (v.empty()) return Value();
            Value r = std::move(v.back());
            v.pop_back();
            return r;
        }
        case Builtin::ArrInsert: {
            need(2);
            const std::int64_t i = int_of(a[0]);
            if (i < 0 || static_cast<std::uint64_t>(i) > v.size())
                fail("insert index " + std::to_string(i) + " is out of bounds for an array of length " + std::to_string(v.size()));
            v.insert(v.begin() + i, std::move(a[1]));
            return Value();
        }
        case Builtin::ArrRemove: {
            need(1);
            const std::int64_t i = index_of(a[0], v.size());
            Value r = std::move(v[static_cast<std::size_t>(i)]);
            v.erase(v.begin() + i);
            return r;
        }
        case Builtin::ArrClear: need(0); v.clear(); return Value();
        case Builtin::ArrSort: {
            need(0);
            if (v.empty()) return Value();
            const VT t = v.front().tag();
            for (auto& x : v) if (x.tag() != t) bad_bytecode("sort of mixed types");
            if (t == VT::Int) std::stable_sort(v.begin(), v.end(), [](const Value& x, const Value& y) { return x.i() < y.i(); });
            else if (t == VT::Float)
                std::stable_sort(v.begin(), v.end(), [](const Value& x, const Value& y) {
                    return !std::isnan(x.f()) && (std::isnan(y.f()) || x.f() < y.f());
                });
            else if (t == VT::Str)
                std::stable_sort(v.begin(), v.end(), [](const Value& x, const Value& y) { return x.as<StrObj>()->s < y.as<StrObj>()->s; });
            else bad_bytecode("sort of unsupported type");
            return Value();
        }
        default: bad_bytecode("unknown mutating builtin");
    }
}

// ---------------------------------------------------------------- entry points and errors
std::string VM::stack_trace() const {
    std::string out;
    std::size_t shown = 0;
    for (auto it = frames_.rbegin(); it != frames_.rend(); ++it, ++shown) {
        if (shown == 20 && frames_.size() > 40) {
            out += "  ... " + std::to_string(frames_.size() - 40) + " more frames ...\n";
            it += static_cast<std::ptrdiff_t>(frames_.size() - 40);
        }
        const bc::Function& fn = *it->fn;
        const std::size_t pc = it->ip > 0 ? it->ip - 1 : 0;
        const std::int32_t line = pc < fn.lines.size() ? fn.lines[pc] : 0;
        const std::string& file = M.files[static_cast<std::size_t>(fn.file)];
        out += "  at " + fn.name + " (" + file + ":" + std::to_string(line) + ")\n";
    }
    return out;
}

std::size_t ReplayLog::output_size() const {
    std::size_t n = 0;
    for (const auto& c : output) n += c.text.size();
    return n;
}

void ReplayLog::flush_new() {
    std::size_t pos = 0;
    for (const auto& c : output) {
        const std::size_t end = pos + c.text.size();
        if (end > shown) {
            const std::size_t from = shown > pos ? shown - pos : 0;
            if (c.is_stderr) std::fflush(stdout);
            std::fwrite(c.text.data() + from, 1, c.text.size() - from, c.is_stderr ? stderr : stdout);
            if (c.is_stderr) std::fflush(stderr);
            shown = end;
        }
        pos = end;
    }
    std::fflush(stdout);
}

void VM::emit(bool to_stderr, const std::string& text) {
    if (opt_.replay) {
        auto& out = opt_.replay->output;
        if (!out.empty() && out.back().is_stderr == to_stderr) out.back().text += text;
        else out.push_back({to_stderr, text});
        return;
    }
    if (to_stderr) { std::fflush(stdout); std::fwrite(text.data(), 1, text.size(), stderr); }
    else std::fwrite(text.data(), 1, text.size(), stdout);
}

void VM::report(const RuntimeError& e) {
    std::fflush(stdout);
    emit(true, e.kind + ": " + e.message + "\n" + stack_trace());
}

int VM::run_main() {
    if (opt_.replay) {
        opt_.replay->output.clear();
        opt_.replay->input_cursor = opt_.replay->write_cursor = 0;
        opt_.replay->shown = opt_.replay->committed;
        opt_.replay->exit_code = -1;
    }
    try {
        run_function(M.entry);
    } catch (const RuntimeError& e) {
        report(e);
        reset();
        return 1;
    } catch (const ExitRequest& x) {
        reset();
        std::fflush(stdout);
        if (opt_.replay) opt_.replay->exit_code = x.code;
        return x.code;
    }
    std::fflush(stdout);
    return 0;
}

bool VM::run_test(std::size_t index, std::string& failure) {
    try {
        run_function(M.tests[index].function);
    } catch (const RuntimeError& e) {
        failure = e.kind + ": " + e.message + "\n" + stack_trace();
        reset();
        return false;
    } catch (const ExitRequest& x) {
        failure = "test called exit(" + std::to_string(x.code) + ")";
        reset();
        return false;
    }
    std::fflush(stdout);
    return true;
}

} // namespace kuro::rt
