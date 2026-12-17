// Runtime values for the bytecode VM.
//
// Scalars are stored inline; strings, arrays, maps, structs, enums and closures live on the
// heap with a non-atomic intrusive reference count. Aggregates have value semantics:
// mutation goes through make_unique(), which copies a shared object first (copy-on-write),
// so a value never changes behind another variable's back.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace kuro::rt {

enum class VT : std::uint8_t { Null, Int, Float, Bool, Str, Arr, Map, Struct, Enum, Fn };

struct Obj {
    std::uint32_t rc = 1;
    VT kind;
    explicit Obj(VT k) : kind(k) {}
    virtual ~Obj() = default;
    Obj(const Obj&) = delete;
    Obj& operator=(const Obj&) = delete;
};

class Value {
public:
    Value() : tag_(VT::Null) { u_.i = 0; }
    static Value integer(std::int64_t v) { Value r; r.tag_ = VT::Int; r.u_.i = v; return r; }
    static Value number(double v) { Value r; r.tag_ = VT::Float; r.u_.f = v; return r; }
    static Value boolean(bool v) { Value r; r.tag_ = VT::Bool; r.u_.i = 0; r.u_.b = v; return r; }
    static Value adopt(Obj* o) { Value r; r.tag_ = o->kind; r.u_.o = o; return r; } // takes ownership of one reference

    Value(const Value& v) : tag_(v.tag_), u_(v.u_) { if (is_heap()) ++u_.o->rc; }
    Value(Value&& v) noexcept : tag_(v.tag_), u_(v.u_) { v.tag_ = VT::Null; v.u_.i = 0; }
    Value& operator=(const Value& v) {
        if (this != &v) { Value tmp(v); swap(tmp); }
        return *this;
    }
    Value& operator=(Value&& v) noexcept {
        if (this != &v) { release(); tag_ = v.tag_; u_ = v.u_; v.tag_ = VT::Null; v.u_.i = 0; }
        return *this;
    }
    ~Value() { release(); }
    void swap(Value& v) noexcept { std::swap(tag_, v.tag_); std::swap(u_, v.u_); }

    VT tag() const { return tag_; }
    bool is_null() const { return tag_ == VT::Null; }
    bool is_heap() const { return tag_ >= VT::Str; }
    std::int64_t i() const { return u_.i; }
    double f() const { return u_.f; }
    bool b() const { return u_.b; }
    Obj* obj() const { return u_.o; }
    template <class T> T* as() const { return static_cast<T*>(u_.o); }
    void set_int(std::int64_t v) { release(); tag_ = VT::Int; u_.i = v; }

private:
    void release();
    VT tag_;
    union { std::int64_t i; double f; bool b; Obj* o; } u_;
};

struct KeyLess {
    bool operator()(const Value& a, const Value& b) const;
};

struct StrObj : Obj { std::string s; explicit StrObj(std::string v) : Obj(VT::Str), s(std::move(v)) {} };
struct ArrObj : Obj { std::vector<Value> v; ArrObj() : Obj(VT::Arr) {} };
struct MapObj : Obj { std::map<Value, Value, KeyLess> m; MapObj() : Obj(VT::Map) {} };
struct StructObj : Obj { std::int32_t type; std::vector<Value> f; explicit StructObj(std::int32_t t) : Obj(VT::Struct), type(t) {} };
struct EnumObj : Obj {
    std::int32_t type, variant;
    std::vector<Value> f;
    EnumObj(std::int32_t t, std::int32_t v) : Obj(VT::Enum), type(t), variant(v) {}
};
struct FnObj : Obj { std::int32_t fn; std::vector<Value> caps; explicit FnObj(std::int32_t f) : Obj(VT::Fn), fn(f) {} };

inline void Value::release() {
    if (is_heap() && --u_.o->rc == 0) delete u_.o;
    tag_ = VT::Null;
}

inline bool KeyLess::operator()(const Value& a, const Value& b) const {
    if (a.tag() != b.tag()) return a.tag() < b.tag();
    switch (a.tag()) {
        case VT::Int: return a.i() < b.i();
        case VT::Bool: return a.b() < b.b();
        case VT::Str: return a.as<StrObj>()->s < b.as<StrObj>()->s;
        default: return false;
    }
}

inline Value make_str(std::string s) { return Value::adopt(new StrObj(std::move(s))); }

// Ensures `v` holds the only reference to its heap object, copying it if shared.
inline void make_unique(Value& v) {
    if (!v.is_heap() || v.obj()->rc == 1) return;
    Obj* o = v.obj();
    Obj* copy = nullptr;
    switch (o->kind) {
        case VT::Arr: { auto* a = new ArrObj(); a->v = static_cast<ArrObj*>(o)->v; copy = a; break; }
        case VT::Map: { auto* m = new MapObj(); m->m = static_cast<MapObj*>(o)->m; copy = m; break; }
        case VT::Struct: { auto* s = new StructObj(static_cast<StructObj*>(o)->type); s->f = static_cast<StructObj*>(o)->f; copy = s; break; }
        case VT::Enum: {
            auto* src = static_cast<EnumObj*>(o);
            auto* e = new EnumObj(src->type, src->variant); e->f = src->f; copy = e; break;
        }
        default: return; // strings and closures are immutable
    }
    v = Value::adopt(copy);
}

} // namespace kuro::rt
