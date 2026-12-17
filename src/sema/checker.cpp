#include "sema/checker.hpp"
#include "runtime/kuro_core.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <set>
#include <sstream>
#include <unordered_map>

namespace kuro {

const char* builtin_name(Builtin b) {
    switch (b) {
        case Builtin::Print: return "print"; case Builtin::Len: return "len"; case Builtin::Str: return "str";
        case Builtin::ToInt: return "int"; case Builtin::ToFloat: return "float";
        case Builtin::ParseInt: return "parse_int"; case Builtin::ParseFloat: return "parse_float";
        case Builtin::Sqrt: return "sqrt"; case Builtin::Floor: return "floor"; case Builtin::Ceil: return "ceil";
        case Builtin::Round: return "round"; case Builtin::Sin: return "sin"; case Builtin::Cos: return "cos";
        case Builtin::Pow: return "pow"; case Builtin::Abs: return "abs"; case Builtin::Min: return "min";
        case Builtin::Max: return "max"; case Builtin::Assert: return "assert"; case Builtin::Panic: return "panic";
        case Builtin::Exit: return "exit"; case Builtin::Input: return "input"; case Builtin::ReadFile: return "read_file";
        case Builtin::WriteFile: return "write_file"; case Builtin::Args: return "args"; case Builtin::Clock: return "clock";
        case Builtin::Env: return "env"; case Builtin::Eprint: return "eprint";
        case Builtin::StrLen: return "String.len"; case Builtin::StrContains: return "String.contains";
        case Builtin::StrStartsWith: return "String.starts_with"; case Builtin::StrEndsWith: return "String.ends_with";
        case Builtin::StrFind: return "String.find"; case Builtin::StrSlice: return "String.slice";
        case Builtin::StrSplit: return "String.split"; case Builtin::StrTrim: return "String.trim";
        case Builtin::StrUpper: return "String.upper"; case Builtin::StrLower: return "String.lower";
        case Builtin::StrReplace: return "String.replace"; case Builtin::StrChars: return "String.chars";
        case Builtin::StrRepeat: return "String.repeat";
        case Builtin::ArrLen: return "Array.len"; case Builtin::ArrPush: return "Array.push"; case Builtin::ArrPop: return "Array.pop";
        case Builtin::ArrInsert: return "Array.insert"; case Builtin::ArrRemove: return "Array.remove";
        case Builtin::ArrClear: return "Array.clear"; case Builtin::ArrContains: return "Array.contains";
        case Builtin::ArrIndexOf: return "Array.index_of"; case Builtin::ArrSlice: return "Array.slice";
        case Builtin::ArrReversed: return "Array.reversed"; case Builtin::ArrSort: return "Array.sort";
        case Builtin::ArrJoin: return "Array.join"; case Builtin::ArrFirst: return "Array.first";
        case Builtin::ArrLast: return "Array.last"; case Builtin::ArrMap: return "Array.map"; case Builtin::ArrFilter: return "Array.filter";
        case Builtin::MapLen: return "Map.len"; case Builtin::MapGet: return "Map.get"; case Builtin::MapContains: return "Map.contains";
        case Builtin::MapRemove: return "Map.remove"; case Builtin::MapKeys: return "Map.keys"; case Builtin::MapValues: return "Map.values";
        case Builtin::Count: break;
    }
    return "?";
}

const std::vector<BuiltinSig>& builtin_function_list() {
    static const std::vector<BuiltinSig> list = {
        {"print", "print(value) -> Void", "Writes a value and a newline to standard output."},
        {"eprint", "eprint(value) -> Void", "Writes a value and a newline to standard error."},
        {"len", "len(value: String | [T] | [K: V]) -> Int", "Length in Unicode code points (String) or elements."},
        {"str", "str(value) -> String", "Converts any printable value to its text form."},
        {"int", "int(value: Int | Float) -> Int", "Truncates a Float toward zero; traps if out of range."},
        {"float", "float(value: Int | Float) -> Float", "Converts to Float."},
        {"parse_int", "parse_int(text: String) -> Int?", "Parses a base-10 integer; null if invalid."},
        {"parse_float", "parse_float(text: String) -> Float?", "Parses a decimal number; null if invalid."},
        {"sqrt", "sqrt(x: Float) -> Float", "Square root."},
        {"floor", "floor(x: Float) -> Float", "Rounds down."},
        {"ceil", "ceil(x: Float) -> Float", "Rounds up."},
        {"round", "round(x: Float) -> Float", "Rounds half away from zero."},
        {"sin", "sin(x: Float) -> Float", "Sine (radians)."},
        {"cos", "cos(x: Float) -> Float", "Cosine (radians)."},
        {"pow", "pow(base: Float, exp: Float) -> Float", "Exponentiation."},
        {"abs", "abs(x: Int | Float) -> same", "Absolute value; traps on Int minimum."},
        {"min", "min(a: T, b: T) -> T", "Smaller of two Ints or Floats."},
        {"max", "max(a: T, b: T) -> T", "Larger of two Ints or Floats."},
        {"assert", "assert(condition: Bool, message: String = \"assertion failed\") -> Void", "Traps when the condition is false."},
        {"panic", "panic(message: String) -> Void", "Stops the program with a runtime error."},
        {"exit", "exit(code: Int) -> Void", "Exits the process with a status code."},
        {"input", "input() -> String?", "Reads one line from standard input; null at end of input."},
        {"read_file", "read_file(path: String) -> String?", "Reads a whole file; null if it cannot be read."},
        {"write_file", "write_file(path: String, contents: String) -> Bool", "Writes a whole file; false on failure."},
        {"args", "args() -> [String]", "Command-line arguments passed after the program."},
        {"clock", "clock() -> Float", "Monotonic time in seconds, for measuring durations."},
        {"env", "env(name: String) -> String?", "Reads an environment variable."},
    };
    return list;
}

std::string const_to_string(const ConstValue& v) {
    switch (v.kind) {
        case TK::Int: return std::to_string(v.i);
        case TK::Bool: return v.b ? "true" : "false";
        case TK::String: return "\"" + v.s + "\"";
        case TK::Float: { std::ostringstream o; o.precision(17); o << v.f; return o.str(); }
        default: return "?";
    }
}

namespace {

struct Sym {
    std::string name;
    TypeP type = nullptr;
    bool mut = false;
    int slot = -1;
    int def = -1;
    bool used = false;
    bool param = false;
    bool capture = false;
    Span span;
};

struct Ctx {
    Ctx* parent = nullptr;
    bool lambda = false;
    bool infer_ret = false;
    TypeP ret = nullptr;
    std::vector<std::unordered_map<std::string, int>> scopes;
    std::vector<Span> scope_ends;
    int next_slot = 0;
    FnDecl* decl = nullptr;
    std::map<int, int> cap_map;   // outer sym -> inner sym
    std::vector<FnDecl::Capture> caps;
    int loop_depth = 0;
    bool const_ctx = false;
};

class Checker {
public:
    Checker(Program& p, DiagnosticBag& d, CheckOptions o) : P(p), D(d), opt(o), T(p.types) {
        static const std::pair<const char*, Builtin> fns[] = {
            {"print", Builtin::Print}, {"eprint", Builtin::Eprint}, {"len", Builtin::Len}, {"str", Builtin::Str},
            {"int", Builtin::ToInt}, {"float", Builtin::ToFloat}, {"parse_int", Builtin::ParseInt},
            {"parse_float", Builtin::ParseFloat}, {"sqrt", Builtin::Sqrt}, {"floor", Builtin::Floor},
            {"ceil", Builtin::Ceil}, {"round", Builtin::Round}, {"sin", Builtin::Sin}, {"cos", Builtin::Cos},
            {"pow", Builtin::Pow}, {"abs", Builtin::Abs}, {"min", Builtin::Min}, {"max", Builtin::Max},
            {"assert", Builtin::Assert}, {"panic", Builtin::Panic}, {"exit", Builtin::Exit},
            {"input", Builtin::Input}, {"read_file", Builtin::ReadFile}, {"write_file", Builtin::WriteFile},
            {"args", Builtin::Args}, {"clock", Builtin::Clock}, {"env", Builtin::Env}};
        for (const auto& [n, b] : fns) builtin_fns[n] = b;
    }

    bool run() {
        collect_types();
        resolve_type_members();
        check_infinite_types();
        collect_functions();
        check_consts();
        for (std::size_t i = 0; i < P.fns.size(); ++i) {
            if (P.fns[i].is_lambda) continue;
            check_function(static_cast<int>(i));
        }
        check_tests();
        check_main();
        return !D.has_errors();
    }

private:
    Program& P;
    DiagnosticBag& D;
    CheckOptions opt;
    TypeTable& T;
    std::unordered_map<std::string, Builtin> builtin_fns;
    std::unordered_map<std::string, int> struct_index, enum_index, fn_index, const_index;
    std::vector<int> struct_def, enum_def, fn_def, const_def;
    std::vector<std::vector<int>> field_def, variant_def;
    std::vector<Sym> syms;
    Ctx* ctx = nullptr;
    std::vector<int> const_state; // 0 = unchecked, 1 = in progress, 2 = done

    // ------------------------------------------------------------------ helpers
    void err(const Span& s, const std::string& m, const std::string& help = {}) { D.error("type", s, m, help); }
    void warn(const Span& s, const std::string& m, const std::string& help = {}) { D.warning("lint", s, m, help); }

    int add_def(const std::string& name, SymKind kind, const std::string& detail, const Span& span,
                const std::string& doc = {}, int owner = -1) {
        SymbolDef d; d.name = name; d.kind = kind; d.detail = detail; d.span = span; d.doc = doc; d.owner = owner;
        P.defs.push_back(std::move(d));
        return static_cast<int>(P.defs.size()) - 1;
    }
    void use(const Span& s, int def) { if (def >= 0) P.uses.push_back({s, def}); }

    bool assignable(TypeP from, TypeP to) const {
        if (is_error(from) || is_error(to)) return true;
        if (from == to) return true;
        if (to->kind == TK::Optional) return from == to->a || from->kind == TK::Null;
        return false;
    }
    void require(Expr& e, TypeP got, TypeP want, const std::string& what) {
        if (assignable(got, want)) {
            if (got && got->kind == TK::Null && want && want->kind == TK::Optional) e.type = want;
            return;
        }
        std::string help;
        if (got->kind == TK::Int && want->kind == TK::Float) help = "convert explicitly with float(...)";
        else if (got->kind == TK::Float && want->kind == TK::Int) help = "convert explicitly with int(...)";
        else if (got->kind == TK::Optional && got->a == want)
            help = "the value may be null; use 'if let', '?" "?' with a default, or match on it";
        else if (got->kind == TK::Null) help = "only optional types (T?) accept null";
        err(e.span, what + ": expected " + type_name(want) + ", found " + type_name(got), help);
    }

    // ------------------------------------------------------------------ declarations
    void collect_types() {
        for (auto& m : P.modules) {
            for (auto& s : m->structs) {
                if (struct_index.count(s->name) || enum_index.count(s->name) || is_primitive_name(s->name)) {
                    err(s->name_span, "type '" + s->name + "' is already defined"); continue;
                }
                const int idx = static_cast<int>(P.structs.size());
                s->index = idx;
                StructInfo info; info.name = s->name; info.decl = s.get();
                info.type = T.nominal(TK::Struct, idx, s->name);
                P.structs.push_back(std::move(info));
                struct_index[s->name] = idx;
                struct_def.push_back(add_def(s->name, SymKind::Struct, "struct " + s->name, s->name_span, s->doc));
            }
            for (auto& e : m->enums) {
                if (struct_index.count(e->name) || enum_index.count(e->name) || is_primitive_name(e->name)) {
                    err(e->name_span, "type '" + e->name + "' is already defined"); continue;
                }
                const int idx = static_cast<int>(P.enums.size());
                e->index = idx;
                EnumInfo info; info.name = e->name; info.decl = e.get();
                info.type = T.nominal(TK::Enum, idx, e->name);
                P.enums.push_back(std::move(info));
                enum_index[e->name] = idx;
                enum_def.push_back(add_def(e->name, SymKind::Enum, "enum " + e->name, e->name_span, e->doc));
            }
        }
    }
    static bool is_primitive_name(const std::string& n) {
        return n == "Int" || n == "Float" || n == "Bool" || n == "String" || n == "Void";
    }

    TypeP resolve_type(const TypeExpr* t) {
        if (!t) return T.void_t();
        switch (t->kind) {
            case TypeExpr::Kind::Named: {
                if (t->name == "Int") return T.int_t();
                if (t->name == "Float") return T.float_t();
                if (t->name == "Bool") return T.bool_t();
                if (t->name == "String") return T.string_t();
                if (t->name == "Void") return T.void_t();
                if (auto it = struct_index.find(t->name); it != struct_index.end()) {
                    use(t->span, struct_def[static_cast<std::size_t>(it->second)]);
                    return P.structs[static_cast<std::size_t>(it->second)].type;
                }
                if (auto it = enum_index.find(t->name); it != enum_index.end()) {
                    use(t->span, enum_def[static_cast<std::size_t>(it->second)]);
                    return P.enums[static_cast<std::size_t>(it->second)].type;
                }
                std::string help;
                if (t->name == "int" || t->name == "i64") help = "did you mean 'Int'?";
                else if (t->name == "float" || t->name == "f64" || t->name == "double") help = "did you mean 'Float'?";
                else if (t->name == "bool") help = "did you mean 'Bool'?";
                else if (t->name == "string" || t->name == "str") help = "did you mean 'String'?";
                err(t->span, "unknown type '" + t->name + "'", help);
                return T.error_t();
            }
            case TypeExpr::Kind::Array: {
                TypeP e = resolve_type(t->args[0].get());
                if (e->kind == TK::Void) { err(t->span, "arrays cannot contain Void"); return T.error_t(); }
                return T.array(e);
            }
            case TypeExpr::Kind::Map: {
                TypeP k = resolve_type(t->args[0].get());
                TypeP v = resolve_type(t->args[1].get());
                if (!is_error(k) && !is_key_type(k)) {
                    err(t->args[0]->span, "map keys must be Int, String, or Bool, not " + type_name(k)); return T.error_t();
                }
                if (v->kind == TK::Void) { err(t->span, "maps cannot contain Void"); return T.error_t(); }
                return T.map(k, v);
            }
            case TypeExpr::Kind::Optional: {
                TypeP inner = resolve_type(t->args[0].get());
                if (inner->kind == TK::Optional) { err(t->span, "nested optional types (T?\?) are not allowed"); return inner; }
                if (inner->kind == TK::Void) { err(t->span, "Void cannot be optional"); return T.error_t(); }
                return T.optional(inner);
            }
            case TypeExpr::Kind::Fn: {
                std::vector<TypeP> ps;
                for (std::size_t i = 0; i + 1 < t->args.size(); ++i) ps.push_back(resolve_type(t->args[i].get()));
                TypeP r = resolve_type(t->args.back().get());
                return T.fn(std::move(ps), r);
            }
        }
        return T.error_t();
    }

    void resolve_type_members() {
        for (std::size_t si = 0; si < P.structs.size(); ++si) {
            auto& info = P.structs[si];
            field_def.emplace_back();
            std::set<std::string> seen;
            for (auto& f : info.decl->fields) {
                if (!seen.insert(f.name).second) err(f.span, "duplicate field '" + f.name + "'");
                TypeP ft = resolve_type(f.type.get());
                if (ft->kind == TK::Void) { err(f.span, "fields cannot have type Void"); ft = T.error_t(); }
                info.field_names.push_back(f.name);
                info.field_types.push_back(ft);
                field_def.back().push_back(add_def(f.name, SymKind::Field, f.name + ": " + type_name(ft), f.span, f.doc,
                                                   struct_def[si]));
            }
        }
        for (std::size_t ei = 0; ei < P.enums.size(); ++ei) {
            auto& info = P.enums[ei];
            variant_def.emplace_back();
            std::set<std::string> seen;
            if (info.decl->variants.empty()) err(info.decl->name_span, "enum '" + info.name + "' must have at least one variant");
            for (auto& v : info.decl->variants) {
                if (!seen.insert(v.name).second) err(v.span, "duplicate variant '" + v.name + "'");
                VariantInfo vi; vi.name = v.name;
                std::string detail = info.name + "." + v.name;
                if (!v.payload.empty()) {
                    detail += "(";
                    for (std::size_t i = 0; i < v.payload.size(); ++i) {
                        TypeP pt = resolve_type(v.payload[i].get());
                        vi.payload.push_back(pt);
                        detail += (i ? ", " : "") + type_name(pt);
                    }
                    detail += ")";
                }
                info.variants.push_back(std::move(vi));
                variant_def.back().push_back(add_def(v.name, SymKind::Variant, detail, v.span, v.doc, enum_def[ei]));
            }
        }
    }

    // A struct or enum may not contain itself by value (it would have infinite size).
    void check_infinite_types() {
        const std::size_t ns = P.structs.size();
        const std::size_t total = ns + P.enums.size();
        std::vector<std::vector<std::size_t>> edges(total);
        auto node_of = [&](TypeP t) -> long {
            if (t && t->kind == TK::Optional) t = t->a;
            if (!t) return -1;
            if (t->kind == TK::Struct) return t->decl;
            if (t->kind == TK::Enum) return static_cast<long>(ns) + t->decl;
            return -1;
        };
        for (std::size_t i = 0; i < ns; ++i)
            for (TypeP f : P.structs[i].field_types) if (long n = node_of(f); n >= 0) edges[i].push_back(static_cast<std::size_t>(n));
        for (std::size_t i = 0; i < P.enums.size(); ++i)
            for (auto& v : P.enums[i].variants)
                for (TypeP f : v.payload) if (long n = node_of(f); n >= 0) edges[ns + i].push_back(static_cast<std::size_t>(n));
        std::vector<int> state(total, 0);
        std::function<bool(std::size_t)> dfs = [&](std::size_t n) -> bool {
            state[n] = 1;
            for (auto m : edges[n]) {
                if (state[m] == 1) return true;
                if (state[m] == 0 && dfs(m)) return true;
            }
            state[n] = 2;
            return false;
        };
        for (std::size_t i = 0; i < total; ++i) {
            std::fill(state.begin(), state.end(), 0);
            if (dfs(i)) {
                const bool is_struct = i < ns;
                const Span sp = is_struct ? P.structs[i].decl->name_span : P.enums[i - ns].decl->name_span;
                const std::string name = is_struct ? P.structs[i].name : P.enums[i - ns].name;
                // Report only types that are themselves on a cycle.
                std::fill(state.begin(), state.end(), 0);
                std::function<bool(std::size_t)> reaches = [&](std::size_t n) -> bool {
                    state[n] = 1;
                    for (auto m : edges[n]) { if (m == i) return true; if (state[m] == 0 && reaches(m)) return true; }
                    return false;
                };
                if (reaches(i))
                    err(sp, "type '" + name + "' contains itself by value and would have infinite size",
                        "store recursive values in an array, for example children: [" + name + "]");
            }
        }
    }

    std::string signature(const FnInfo& f) const {
        std::string s = "fn " + f.qualified + "(";
        bool first = true;
        if (f.has_self) { s += f.self_mut ? "var self" : "self"; first = false; }
        for (std::size_t i = 0; i < f.params.size(); ++i) {
            if (!first) s += ", ";
            first = false;
            s += f.decl->params[i].name + ": " + type_name(f.params[i]);
        }
        s += ")";
        if (f.ret->kind != TK::Void) s += " -> " + type_name(f.ret);
        return s;
    }

    int register_fn(FnDecl* d, int owner, bool owner_is_enum, TypeP self_type, const std::string& owner_name) {
        FnInfo info;
        info.name = d->name;
        info.qualified = owner_name.empty() ? d->name : owner_name + "." + d->name;
        info.decl = d; info.owner = owner; info.owner_is_enum = owner_is_enum;
        info.has_self = d->has_self; info.self_mut = d->self_mutable; info.self_type = self_type;
        for (auto& p : d->params) {
            if (!p.type) { err(p.span, "parameter '" + p.name + "' needs a type annotation"); info.params.push_back(T.error_t()); continue; }
            TypeP pt = resolve_type(p.type.get());
            if (pt->kind == TK::Void) { err(p.span, "parameters cannot have type Void"); pt = T.error_t(); }
            info.params.push_back(pt);
        }
        info.ret = d->ret ? resolve_type(d->ret.get()) : T.void_t();
        const int idx = static_cast<int>(P.fns.size());
        d->index = idx;
        P.fns.push_back(std::move(info));
        const int owner_def = owner < 0 ? -1
                              : owner_is_enum ? enum_def[static_cast<std::size_t>(owner)]
                                              : struct_def[static_cast<std::size_t>(owner)];
        fn_def.push_back(add_def(d->name, owner >= 0 ? SymKind::Method : SymKind::Function,
                                 signature(P.fns.back()), d->name_span, d->doc, owner_def));
        return idx;
    }

    void collect_functions() {
        for (auto& m : P.modules) {
            for (auto& f : m->functions) {
                if (fn_index.count(f->name)) { err(f->name_span, "function '" + f->name + "' is already defined"); }
                if (builtin_fns.count(f->name))
                    err(f->name_span, "'" + f->name + "' is a built-in function and cannot be redefined");
                const int idx = register_fn(f.get(), -1, false, nullptr, "");
                if (!fn_index.count(f->name)) fn_index[f->name] = idx;
            }
        }
        for (auto& m : P.modules) {
            for (auto& impl : m->impls) {
                std::map<std::string, int>* methods = nullptr;
                int owner = -1; bool is_enum = false; TypeP self_type = nullptr;
                std::vector<std::string>* field_names = nullptr;
                if (auto it = struct_index.find(impl->type_name); it != struct_index.end()) {
                    owner = it->second; methods = &P.structs[static_cast<std::size_t>(owner)].methods;
                    self_type = P.structs[static_cast<std::size_t>(owner)].type;
                    field_names = &P.structs[static_cast<std::size_t>(owner)].field_names;
                    use(impl->name_span, struct_def[static_cast<std::size_t>(owner)]);
                } else if (auto it2 = enum_index.find(impl->type_name); it2 != enum_index.end()) {
                    owner = it2->second; is_enum = true; methods = &P.enums[static_cast<std::size_t>(owner)].methods;
                    self_type = P.enums[static_cast<std::size_t>(owner)].type;
                    use(impl->name_span, enum_def[static_cast<std::size_t>(owner)]);
                } else {
                    err(impl->name_span, "cannot add methods to unknown type '" + impl->type_name + "'",
                        "methods can be added to structs and enums declared in this program");
                    continue;
                }
                for (auto& f : impl->methods) {
                    if (methods->count(f->name)) { err(f->name_span, "method '" + f->name + "' is already defined"); continue; }
                    if (field_names && std::find(field_names->begin(), field_names->end(), f->name) != field_names->end())
                        err(f->name_span, "method '" + f->name + "' has the same name as a field");
                    (*methods)[f->name] = register_fn(f.get(), owner, is_enum, self_type, impl->type_name);
                }
            }
        }
        for (auto& [name, idx] : fn_index) {
            if (name == "main") {
                const auto& f = P.fns[static_cast<std::size_t>(idx)];
                if (!f.params.empty() || f.ret->kind != TK::Void)
                    err(f.decl->name_span, "'main' must take no parameters and return nothing");
                else P.user_main = idx;
            }
        }
    }

    // ------------------------------------------------------------------ constants
    void check_consts() {
        for (auto& m : P.modules) {
            for (auto& c : m->consts) {
                if (const_index.count(c->name) || fn_index.count(c->name)) {
                    err(c->name_span, "'" + c->name + "' is already defined"); continue;
                }
                const int idx = static_cast<int>(P.consts.size());
                c->index = idx;
                ConstInfo info; info.name = c->name; info.decl = c.get();
                P.consts.push_back(info);
                const_index[c->name] = idx;
                const_def.push_back(add_def(c->name, SymKind::Const, "const " + c->name, c->name_span, c->doc));
            }
        }
        const_state.assign(P.consts.size(), 0);
        for (std::size_t i = 0; i < P.consts.size(); ++i) check_const(static_cast<int>(i));
    }

    void check_const(int idx) {
        auto& info = P.consts[static_cast<std::size_t>(idx)];
        if (const_state[static_cast<std::size_t>(idx)] == 2) return;
        if (const_state[static_cast<std::size_t>(idx)] == 1) {
            err(info.decl->name_span, "constant '" + info.name + "' depends on itself");
            info.type = T.error_t();
            return;
        }
        const_state[static_cast<std::size_t>(idx)] = 1;
        Ctx c; c.const_ctx = true; c.scopes.emplace_back();
        Ctx* saved = ctx; ctx = &c;
        TypeP want = info.decl->type ? resolve_type(info.decl->type.get()) : nullptr;
        TypeP got = expr(*info.decl->value, want);
        ctx = saved;
        if (want) require(*info.decl->value, got, want, "constant type mismatch");
        info.type = want ? want : got;
        if (!is_error(info.type) && info.type->kind != TK::Int && info.type->kind != TK::Float &&
            info.type->kind != TK::Bool && info.type->kind != TK::String) {
            err(info.decl->name_span, "constants must be Int, Float, Bool, or String, not " + type_name(info.type));
            info.type = T.error_t();
        }
        if (!is_error(info.type)) {
            bool ok = true;
            info.value = eval_const(*info.decl->value, ok);
            if (!ok) info.type = T.error_t();
        }
        P.defs[static_cast<std::size_t>(const_def[static_cast<std::size_t>(idx)])].detail =
            "const " + info.name + ": " + type_name(info.type) + (is_error(info.type) ? "" : " = " + const_to_string(info.value));
        const_state[static_cast<std::size_t>(idx)] = 2;
    }

    ConstValue eval_const(const Expr& e, bool& ok) {
        ConstValue v;
        auto fail = [&](const std::string& m) { if (ok) err(e.span, m); ok = false; return v; };
        switch (e.kind) {
            case Expr::Kind::Int: v.kind = TK::Int; v.i = e.int_value; return v;
            case Expr::Kind::Float: v.kind = TK::Float; v.f = e.float_value; return v;
            case Expr::Kind::Bool: v.kind = TK::Bool; v.b = e.bool_value; return v;
            case Expr::Kind::String: v.kind = TK::String; v.s = e.text; return v;
            case Expr::Kind::Ident:
                if (e.ref == RefKind::Const) return P.consts[static_cast<std::size_t>(e.ref_id)].value;
                return fail("constant expressions may only use literals and other constants");
            case Expr::Kind::Unary: {
                ConstValue r = eval_const(*e.right, ok);
                if (!ok) return v;
                if (e.op == "!") { r.b = !r.b; return r; }
                if (r.kind == TK::Int) {
                    if (r.i == std::numeric_limits<std::int64_t>::min()) return fail("integer overflow in constant expression");
                    r.i = -r.i;
                } else r.f = -r.f;
                return r;
            }
            case Expr::Kind::Logical: {
                ConstValue l = eval_const(*e.left, ok), r = eval_const(*e.right, ok);
                v.kind = TK::Bool; v.b = e.op == "and" ? (l.b && r.b) : (l.b || r.b);
                return v;
            }
            case Expr::Kind::Binary: {
                ConstValue l = eval_const(*e.left, ok), r = eval_const(*e.right, ok);
                if (!ok) return v;
                const std::string& op = e.op;
                if (op == "==" || op == "!=" || op == "<" || op == "<=" || op == ">" || op == ">=") {
                    int c = 0;
                    if (l.kind == TK::Int) c = l.i < r.i ? -1 : l.i > r.i ? 1 : 0;
                    else if (l.kind == TK::Float) c = l.f < r.f ? -1 : l.f > r.f ? 1 : 0;
                    else if (l.kind == TK::String) c = l.s.compare(r.s) < 0 ? -1 : l.s.compare(r.s) > 0 ? 1 : 0;
                    else c = l.b == r.b ? 0 : 1;
                    v.kind = TK::Bool;
                    v.b = op == "==" ? c == 0 : op == "!=" ? c != 0 : op == "<" ? c < 0 : op == "<=" ? c <= 0 : op == ">" ? c > 0 : c >= 0;
                    if (l.kind == TK::Float && (std::isnan(l.f) || std::isnan(r.f))) v.b = op == "!=";
                    return v;
                }
                if (l.kind == TK::String) { v.kind = TK::String; v.s = l.s + r.s; return v; }
                if (l.kind == TK::Float) {
                    v.kind = TK::Float;
                    v.f = op == "+" ? l.f + r.f : op == "-" ? l.f - r.f : op == "*" ? l.f * r.f : op == "/" ? l.f / r.f : std::fmod(l.f, r.f);
                    return v;
                }
                v.kind = TK::Int;
                std::int64_t out = 0;
                bool overflow = false;
                if (op == "+") overflow = kr::add_overflow(l.i, r.i, &out);
                else if (op == "-") overflow = kr::sub_overflow(l.i, r.i, &out);
                else if (op == "*") overflow = kr::mul_overflow(l.i, r.i, &out);
                else {
                    if (r.i == 0) return fail("division by zero in constant expression");
                    if (l.i == std::numeric_limits<std::int64_t>::min() && r.i == -1) return fail("integer overflow in constant expression");
                    out = op == "/" ? l.i / r.i : l.i % r.i;
                }
                if (overflow) return fail("integer overflow in constant expression");
                v.i = out;
                return v;
            }
            default:
                return fail("this expression cannot be evaluated at compile time");
        }
    }

    // ------------------------------------------------------------------ scopes and symbols
    void push_scope(const Span& end) { ctx->scopes.emplace_back(); ctx->scope_ends.push_back(end); }
    void pop_scope() {
        for (auto& [name, id] : ctx->scopes.back()) {
            const Sym& s = syms[static_cast<std::size_t>(id)];
            if (opt.warn_unused && !s.used && !s.param && !s.capture && name != "self" && !name.empty() && name[0] != '_')
                warn(s.span, "unused variable '" + name + "'", "remove it or rename it to '_" + name + "'");
        }
        ctx->scopes.pop_back();
        ctx->scope_ends.pop_back();
    }
    int declare(const std::string& name, TypeP type, bool mut, const Span& span, bool param = false) {
        auto& scope = ctx->scopes.back();
        if (scope.count(name) && name != "_") err(span, "'" + name + "' is already declared in this scope");
        Sym s; s.name = name; s.type = type; s.mut = mut; s.slot = ctx->next_slot++; s.span = span; s.param = param;
        const Span end = ctx->scope_ends.empty() ? Span{} : ctx->scope_ends.back();
        s.def = add_def(name, param ? SymKind::Param : SymKind::Local,
                        std::string(mut ? "var " : "let ") + name + ": " + type_name(type), span);
        P.defs.back().scope_end = end;
        syms.push_back(s);
        const int id = static_cast<int>(syms.size()) - 1;
        scope[name] = id;
        return id;
    }
    int lookup_in(Ctx* c, const std::string& name) {
        for (auto it = c->scopes.rbegin(); it != c->scopes.rend(); ++it) {
            auto f = it->find(name);
            if (f != it->end()) return f->second;
        }
        if (c->lambda && c->parent) {
            const int outer = lookup_in(c->parent, name);
            if (outer < 0) return -1;
            syms[static_cast<std::size_t>(outer)].used = true;
            if (auto f = c->cap_map.find(outer); f != c->cap_map.end()) return f->second;
            Sym s = syms[static_cast<std::size_t>(outer)];
            s.mut = false; s.capture = true; s.used = true;
            s.slot = -1; // assigned after parameters are known; see finish_lambda
            syms.push_back(s);
            const int inner = static_cast<int>(syms.size()) - 1;
            c->cap_map[outer] = inner;
            FnDecl::Capture cap;
            cap.outer_slot = syms[static_cast<std::size_t>(outer)].slot;
            cap.outer_kind = outer; cap.inner_slot = inner; cap.name = name;
            c->caps.push_back(cap);
            return inner;
        }
        return -1;
    }

    // ------------------------------------------------------------------ functions
    void check_function(int idx) {
        FnInfo& f = P.fns[static_cast<std::size_t>(idx)];
        Ctx c; c.ret = f.ret; c.decl = f.decl;
        Ctx* saved = ctx; ctx = &c;
        push_scope(f.decl->body.close);
        if (f.has_self) {
            const int s = declare("self", f.self_type, f.self_mut, f.decl->name_span, true);
            syms[static_cast<std::size_t>(s)].used = true;
        }
        for (std::size_t i = 0; i < f.params.size(); ++i) {
            auto& p = f.decl->params[i];
            const int s = declare(p.name, f.params[i], false, p.span, true);
            p.slot = syms[static_cast<std::size_t>(s)].slot;
        }
        FnDecl* decl = f.decl;
        const TypeP ret = f.ret;
        const std::string qualified = f.qualified;
        // checking the body appends closures to P.fns, which invalidates `f`
        block_body(decl->body);
        if (ret->kind != TK::Void && !terminates(decl->body))
            err(decl->body.close, "function '" + qualified + "' must return a value of type " + type_name(ret) + " on every path",
                "add a return statement at the end of the function");
        pop_scope();
        decl->num_slots = c.next_slot;
        ctx = saved;
    }

    void check_tests() {
        for (auto& m : P.modules) {
            for (auto& t : m->tests) {
                t->index = static_cast<int>(P.tests.size());
                P.tests.push_back(t.get());
                Ctx c; c.ret = T.void_t();
                Ctx* saved = ctx; ctx = &c;
                push_scope(t->body.close);
                block_body(t->body);
                pop_scope();
                t->num_slots = c.next_slot;
                ctx = saved;
            }
        }
    }

    void check_main() {
        Ctx c; c.ret = T.void_t();
        Ctx* saved = ctx; ctx = &c;
        push_scope(Span{});
        for (std::size_t i = 1; i < P.modules.size(); ++i) {
            for (auto& s : P.modules[i]->statements)
                err(s->span, "imported files may only contain declarations, not top-level statements");
        }
        for (auto& s : P.root().statements) stmt(*s);
        pop_scope();
        P.main_slots = c.next_slot;
        ctx = saved;
    }

    void block_body(Block& b) {
        bool dead = false;
        for (auto& s : b.stmts) {
            if (dead) { warn(s->span, "unreachable code"); dead = false; }
            stmt(*s);
            if (s->kind == Stmt::Kind::Return || s->kind == Stmt::Kind::Break || s->kind == Stmt::Kind::Continue) dead = true;
        }
    }
    void scoped_block(Block& b) {
        push_scope(b.close);
        block_body(b);
        pop_scope();
    }

    bool is_terminating_call(const Expr& e) const {
        return e.kind == Expr::Kind::Call && e.ref == RefKind::Builtin &&
               (e.ref_id == static_cast<int>(Builtin::Panic) || e.ref_id == static_cast<int>(Builtin::Exit));
    }
    bool contains_break(const Block& b) const {
        for (auto& s : b.stmts) {
            if (s->kind == Stmt::Kind::Break) return true;
            if (s->kind == Stmt::Kind::If || s->kind == Stmt::Kind::IfLet) {
                if (contains_break(s->body)) return true;
                if (s->else_block && contains_break(*s->else_block)) return true;
                const Stmt* e = s->else_if.get();
                while (e) {
                    if (contains_break(e->body) || (e->else_block && contains_break(*e->else_block))) return true;
                    e = e->else_if.get();
                }
            }
            if (s->kind == Stmt::Kind::Block && contains_break(s->body)) return true;
            if (s->kind == Stmt::Kind::Expr && s->expr->kind == Expr::Kind::Match)
                for (auto& a : s->expr->arms) if (a.block && contains_break(*a.block)) return true;
        }
        return false;
    }
    bool terminates(const Block& b) const {
        for (auto& s : b.stmts) if (terminates(*s)) return true;
        return false;
    }
    bool terminates(const Stmt& s) const {
        switch (s.kind) {
            case Stmt::Kind::Return: return true;
            case Stmt::Kind::Block: return terminates(s.body);
            case Stmt::Kind::Expr:
                if (is_terminating_call(*s.expr)) return true;
                if (s.expr->kind == Expr::Kind::Match) {
                    if (s.expr->arms.empty()) return false;
                    for (auto& a : s.expr->arms) {
                        if (a.block) { if (!terminates(*a.block)) return false; }
                        else if (!is_terminating_call(*a.expr)) return false;
                    }
                    return true;
                }
                return false;
            case Stmt::Kind::If: case Stmt::Kind::IfLet:
                if (!terminates(s.body)) return false;
                if (s.else_if) return terminates(*s.else_if);
                return s.else_block && terminates(*s.else_block);
            case Stmt::Kind::While:
                return s.expr->kind == Expr::Kind::Bool && s.expr->bool_value && !contains_break(s.body);
            default: return false;
        }
    }

    // ------------------------------------------------------------------ statements
    void stmt(Stmt& s) {
        switch (s.kind) {
            case Stmt::Kind::Let: {
                TypeP want = s.declared_type ? resolve_type(s.declared_type.get()) : nullptr;
                TypeP got = expr(*s.expr, want);
                if (want) require(*s.expr, got, want, "type mismatch in declaration of '" + s.name + "'");
                TypeP t = want ? want : got;
                if (t->kind == TK::Null) {
                    err(s.expr->span, "cannot infer a type from 'null'", "add a type annotation, for example: var " + s.name + ": String? = null");
                    t = T.error_t();
                } else if (t->kind == TK::Void) {
                    err(s.expr->span, "cannot store the result of an expression that returns nothing");
                    t = T.error_t();
                }
                s.type = t;
                const int id = declare(s.name, t, s.mutable_binding, s.name_span);
                s.slot = syms[static_cast<std::size_t>(id)].slot;
                return;
            }
            case Stmt::Kind::Expr: {
                TypeP t = expr(*s.expr, nullptr);
                (void)t;
                const auto k = s.expr->kind;
                if (k != Expr::Kind::Call && k != Expr::Kind::MethodCall && k != Expr::Kind::Match && !is_error(t))
                    warn(s.expr->span, "expression result is unused");
                return;
            }
            case Stmt::Kind::Assign: return assign(s);
            case Stmt::Kind::If: {
                TypeP c = expr(*s.expr, T.bool_t());
                if (!is_error(c) && c->kind != TK::Bool) bool_condition_error(*s.expr, c);
                scoped_block(s.body);
                if (s.else_if) stmt(*s.else_if);
                if (s.else_block) scoped_block(*s.else_block);
                return;
            }
            case Stmt::Kind::IfLet: {
                TypeP t = expr(*s.expr, nullptr);
                TypeP inner = T.error_t();
                if (!is_error(t)) {
                    if (t->kind != TK::Optional) err(s.expr->span, "'if let' requires an optional value, found " + type_name(t),
                                                     "use a plain 'let' for values that cannot be null");
                    else inner = t->a;
                }
                s.type = inner;
                push_scope(s.body.close);
                const int id = declare(s.name, inner, false, s.name_span);
                s.slot = syms[static_cast<std::size_t>(id)].slot;
                block_body(s.body);
                pop_scope();
                if (s.else_if) stmt(*s.else_if);
                if (s.else_block) scoped_block(*s.else_block);
                return;
            }
            case Stmt::Kind::While: {
                TypeP c = expr(*s.expr, T.bool_t());
                if (!is_error(c) && c->kind != TK::Bool) bool_condition_error(*s.expr, c);
                ++ctx->loop_depth;
                scoped_block(s.body);
                --ctx->loop_depth;
                return;
            }
            case Stmt::Kind::For: return for_stmt(s);
            case Stmt::Kind::Return: {
                if (ctx->infer_ret) {
                    TypeP got = s.expr ? expr(*s.expr, nullptr) : T.void_t();
                    if (got->kind == TK::Null) { err(s.expr->span, "cannot infer a closure return type from 'null'", "annotate the closure: fn(...) -> T? { ... }"); got = T.error_t(); }
                    ctx->ret = got; ctx->infer_ret = false;
                    return;
                }
                TypeP want = ctx->ret ? ctx->ret : T.void_t();
                if (!s.expr) {
                    if (want->kind != TK::Void) err(s.span, "missing return value: expected " + type_name(want));
                    return;
                }
                TypeP got = expr(*s.expr, want);
                if (want->kind == TK::Void) {
                    if (!is_error(got) && got->kind != TK::Void)
                        err(s.expr->span, "this function does not return a value", "declare a return type, for example: -> " + type_name(got));
                    return;
                }
                require(*s.expr, got, want, "wrong return type");
                return;
            }
            case Stmt::Kind::Break: case Stmt::Kind::Continue:
                if (ctx->loop_depth == 0)
                    err(s.span, std::string("'") + (s.kind == Stmt::Kind::Break ? "break" : "continue") + "' outside of a loop");
                return;
            case Stmt::Kind::Block: scoped_block(s.body); return;
        }
    }

    void bool_condition_error(Expr& e, TypeP got) {
        std::string help = "KuroScript has no implicit truthiness";
        if (got->kind == TK::Int || got->kind == TK::Float) help += "; compare explicitly, for example: x != 0";
        else if (got->kind == TK::Optional) help += "; use 'if let value = ...' or compare with null";
        else if (got->kind == TK::String || got->kind == TK::Array) help += "; check the length, for example: len(x) > 0";
        err(e.span, "condition must be Bool, found " + type_name(got), help);
    }

    void for_stmt(Stmt& s) {
        TypeP elem = T.error_t();
        TypeP t = expr(*s.expr, s.range_end ? T.int_t() : nullptr);
        if (s.range_end) {
            TypeP e = expr(*s.range_end, T.int_t());
            if (!is_error(t) && t->kind != TK::Int) err(s.expr->span, "range bounds must be Int, found " + type_name(t));
            if (!is_error(e) && e->kind != TK::Int) err(s.range_end->span, "range bounds must be Int, found " + type_name(e));
            elem = T.int_t();
        } else if (!is_error(t)) {
            if (t->kind == TK::Array) elem = t->a;
            else if (t->kind == TK::Map) elem = t->a;
            else if (t->kind == TK::String) elem = T.string_t();
            else err(s.expr->span, "cannot iterate over " + type_name(t),
                     "iterate over a range (0..n), an array, a map (its keys), or a string (its characters)");
        }
        s.type = elem;
        ++ctx->loop_depth;
        push_scope(s.body.close);
        // hidden iteration state
        s.temp_slot = ctx->next_slot++;
        s.temp_slot2 = ctx->next_slot++;
        const int id = declare(s.name, elem, false, s.name_span);
        s.slot = syms[static_cast<std::size_t>(id)].slot;
        block_body(s.body);
        pop_scope();
        --ctx->loop_depth;
    }

    // Validates that `e` names a mutable storage location and marks the root as used.
    bool check_place(Expr& e, bool outermost) {
        switch (e.kind) {
            case Expr::Kind::Ident: {
                if (e.ref != RefKind::Local) {
                    if (e.ref == RefKind::Const) err(e.span, "cannot assign to constant '" + e.text + "'");
                    else if (e.ref == RefKind::Function) err(e.span, "cannot assign to function '" + e.text + "'");
                    return false;
                }
                const Sym& s = syms[static_cast<std::size_t>(e.temp_slot)];
                if (s.capture) {
                    err(e.span, "cannot modify captured variable '" + e.text + "'",
                        "closures capture copies of variables; return a new value instead");
                    return false;
                }
                if (!s.mut) {
                    if (e.text == "self") err(e.span, "cannot modify 'self' in a non-mutating method", "declare the method with 'var self'");
                    else if (s.param) err(e.span, "cannot assign to parameter '" + e.text + "'", "copy it into a local: var " + e.text + "2 = " + e.text);
                    else err(e.span, "cannot assign to '" + e.text + "' because it was declared with 'let'",
                             "declare it with 'var' to make it mutable");
                    return false;
                }
                return true;
            }
            case Expr::Kind::Field:
                if (e.field_index < 0) { err(e.span, "this field cannot be assigned"); return false; }
                return check_place(*e.left, false);
            case Expr::Kind::Index:
                if (e.left->type && e.left->type->kind == TK::Map && !outermost) {
                    err(e.span, "map entries cannot be modified in place",
                        "read the value, change it, and store it back: var v = m[k] ?" "? default; ...; m[k] = v");
                    return false;
                }
                if (e.left->type && e.left->type->kind == TK::String) { err(e.span, "strings are immutable; build a new string instead"); return false; }
                return check_place(*e.left, false);
            default:
                err(e.span, "this expression is not a storage location and cannot be modified",
                    "assign to a variable, field, or element; temporary values cannot be changed");
                return false;
        }
    }

    void assign(Stmt& s) {
        TypeP target = expr(*s.target, nullptr);
        bool map_target = s.target->kind == Expr::Kind::Index && s.target->left->type && s.target->left->type->kind == TK::Map;
        TypeP want = target;
        if (map_target) {
            want = s.target->left->type->b;
            if (s.assign_op != "=") {
                err(s.span, "compound assignment is not supported on map entries because they may be missing",
                    "write it explicitly: m[k] = (m[k] ?" "? 0) + 1");
            }
        }
        if (s.target->kind == Expr::Kind::Ident || s.target->kind == Expr::Kind::Field || s.target->kind == Expr::Kind::Index)
            check_place(*s.target, true);
        else {
            err(s.target->span, "invalid assignment target", "assign to a variable, field, or element");
        }
        if (s.assign_op == "=") {
            TypeP got = expr(*s.expr, want);
            require(*s.expr, got, want, "type mismatch in assignment");
            return;
        }
        TypeP got = expr(*s.expr, want);
        const std::string op = s.assign_op.substr(0, 1);
        TypeP result = arith_result(op, want, got, s.span);
        if (!is_error(result) && !is_error(want) && result != want)
            err(s.span, "compound assignment '" + s.assign_op + "' produces " + type_name(result) + " but the target is " + type_name(want));
        // reserve scratch slots for evaluating index keys once
        s.temp_slot = ctx->next_slot;
        ctx->next_slot += 8;
    }

    TypeP arith_result(const std::string& op, TypeP l, TypeP r, const Span& sp) {
        if (is_error(l) || is_error(r)) return T.error_t();
        if (op == "+" && l->kind == TK::String && r->kind == TK::String) return T.string_t();
        if (l == r && (l->kind == TK::Int || l->kind == TK::Float)) return l;
        std::string help;
        if ((l->kind == TK::Int && r->kind == TK::Float) || (l->kind == TK::Float && r->kind == TK::Int))
            help = "mixing Int and Float requires an explicit conversion with float(...) or int(...)";
        else if (op == "+" && (l->kind == TK::String || r->kind == TK::String))
            help = "use string interpolation, for example: \"total: {count}\", or str(value)";
        else if (l->kind == TK::Optional || r->kind == TK::Optional)
            help = "unwrap the optional first with 'if let' or '?" "?'";
        err(sp, "operator '" + op + "' cannot be applied to " + type_name(l) + " and " + type_name(r), help);
        return T.error_t();
    }

    // ------------------------------------------------------------------ expressions
    TypeP set(Expr& e, TypeP t) { e.type = t; return t; }

    TypeP expr(Expr& e, TypeP expected) {
        if (ctx && ctx->const_ctx) {
            switch (e.kind) {
                case Expr::Kind::Int: case Expr::Kind::Float: case Expr::Kind::Bool: case Expr::Kind::String:
                case Expr::Kind::Ident: case Expr::Kind::Unary: case Expr::Kind::Binary: case Expr::Kind::Logical:
                    break;
                default:
                    err(e.span, "constant expressions may only use literals, operators, and other constants");
                    return set(e, T.error_t());
            }
        }
        switch (e.kind) {
            case Expr::Kind::Int:
                return set(e, T.int_t());
            case Expr::Kind::Float: return set(e, T.float_t());
            case Expr::Kind::String: return set(e, T.string_t());
            case Expr::Kind::Bool: return set(e, T.bool_t());
            case Expr::Kind::Null:
                if (expected && expected->kind == TK::Optional) return set(e, expected);
                return set(e, T.null_t());
            case Expr::Kind::Interp: {
                for (auto& part : e.args) {
                    TypeP t = expr(*part, nullptr);
                    if (!is_error(t) && !printable(t)) err(part->span, "cannot interpolate a value of type " + type_name(t));
                }
                return set(e, T.string_t());
            }
            case Expr::Kind::Ident: return ident(e);
            case Expr::Kind::Unary: {
                TypeP t = expr(*e.right, e.op == "!" ? T.bool_t() : expected);
                if (is_error(t)) return set(e, t);
                if (e.op == "!") {
                    if (t->kind != TK::Bool) { err(e.span, "operator '!' requires Bool, found " + type_name(t)); return set(e, T.error_t()); }
                    return set(e, t);
                }
                if (!is_numeric(t)) { err(e.span, "operator '-' requires Int or Float, found " + type_name(t)); return set(e, T.error_t()); }
                return set(e, t);
            }
            case Expr::Kind::Binary: return binary(e);
            case Expr::Kind::Logical: {
                TypeP l = expr(*e.left, T.bool_t());
                TypeP r = expr(*e.right, T.bool_t());
                if (!is_error(l) && l->kind != TK::Bool) err(e.left->span, "'" + e.op + "' requires Bool operands, found " + type_name(l));
                if (!is_error(r) && r->kind != TK::Bool) err(e.right->span, "'" + e.op + "' requires Bool operands, found " + type_name(r));
                return set(e, T.bool_t());
            }
            case Expr::Kind::Coalesce: {
                TypeP l = expr(*e.left, expected ? T.optional(expected) : nullptr);
                if (is_error(l)) { expr(*e.right, nullptr); return set(e, l); }
                if (l->kind != TK::Optional) {
                    err(e.left->span, "left side of '?" "?' must be optional, found " + type_name(l));
                    expr(*e.right, l);
                    return set(e, T.error_t());
                }
                TypeP r = expr(*e.right, l->a);
                if (assignable(r, l->a)) return set(e, l->a);
                if (r == l) return set(e, l);
                require(*e.right, r, l->a, "default value of '?" "?' has the wrong type");
                return set(e, T.error_t());
            }
            case Expr::Kind::Call: return call(e, expected);
            case Expr::Kind::MethodCall: return method_call(e, expected);
            case Expr::Kind::Field: return field(e);
            case Expr::Kind::Index: return index(e);
            case Expr::Kind::Array: return array_lit(e, expected);
            case Expr::Kind::Map: return map_lit(e, expected);
            case Expr::Kind::StructLit: return struct_lit(e);
            case Expr::Kind::Lambda: return lambda(e, expected);
            case Expr::Kind::Match: return match_expr(e, expected);
            case Expr::Kind::EnumCase: case Expr::Kind::If: break;
        }
        return set(e, T.error_t());
    }

    bool printable(TypeP t) const {
        if (!t) return false;
        switch (t->kind) {
            case TK::Void: case TK::Fn: return false;
            case TK::Array: case TK::Optional: return printable(t->a);
            case TK::Map: return printable(t->a) && printable(t->b);
            default: return true;
        }
    }
    bool comparable_eq(TypeP t) const {
        if (!t) return false;
        switch (t->kind) {
            case TK::Fn: case TK::Void: return false;
            case TK::Array: case TK::Optional: return comparable_eq(t->a);
            case TK::Map: return comparable_eq(t->b);
            case TK::Struct:
                for (TypeP f : P.structs[static_cast<std::size_t>(t->decl)].field_types) if (!comparable_eq(f)) return false;
                return true;
            case TK::Enum:
                for (auto& v : P.enums[static_cast<std::size_t>(t->decl)].variants)
                    for (TypeP f : v.payload) if (!comparable_eq(f)) return false;
                return true;
            default: return true;
        }
    }

    TypeP ident(Expr& e) {
        if (ctx && !ctx->const_ctx) {
            const int id = lookup_in(ctx, e.text);
            if (id >= 0) {
                Sym& s = syms[static_cast<std::size_t>(id)];
                s.used = true;
                if (s.capture) {
                    // mark the outer original as used too
                    for (Ctx* c = ctx; c; c = c->parent) (void)c;
                }
                e.ref = RefKind::Local;
                e.temp_slot = id;           // symbol id (used by place checks)
                e.ref_id = s.slot;          // may be -1 for captures until finalized
                use(e.span, s.def);
                return set(e, s.type);
            }
        }
        if (auto it = const_index.find(e.text); it != const_index.end()) {
            check_const(it->second);
            e.ref = RefKind::Const; e.ref_id = it->second;
            use(e.span, const_def[static_cast<std::size_t>(it->second)]);
            return set(e, P.consts[static_cast<std::size_t>(it->second)].type);
        }
        if (ctx && ctx->const_ctx) {
            err(e.span, "unknown constant '" + e.text + "'");
            return set(e, T.error_t());
        }
        if (auto it = fn_index.find(e.text); it != fn_index.end()) {
            const FnInfo& f = P.fns[static_cast<std::size_t>(it->second)];
            e.ref = RefKind::Function; e.ref_id = it->second;
            use(e.span, fn_def[static_cast<std::size_t>(it->second)]);
            return set(e, T.fn(f.params, f.ret));
        }
        if (builtin_fns.count(e.text)) {
            err(e.span, "built-in function '" + e.text + "' cannot be used as a value",
                "wrap it in a closure: fn(x) => " + e.text + "(x)");
            return set(e, T.error_t());
        }
        if (struct_index.count(e.text) || enum_index.count(e.text)) {
            err(e.span, "'" + e.text + "' is a type, not a value");
            return set(e, T.error_t());
        }
        std::string help = suggest(e.text);
        bool script_var = false;
        for (auto& s : P.root().statements)
            if (s->kind == Stmt::Kind::Let && s->name == e.text) script_var = true;
        if (script_var && ctx && ctx->decl)
            help = "functions cannot read top-level script variables; pass it as a parameter or declare it with 'const'";
        err(e.span, "unknown name '" + e.text + "'", help);
        return set(e, T.error_t());
    }

    std::string suggest(const std::string& name) const {
        auto distance = [](const std::string& a, const std::string& b) {
            std::vector<std::size_t> prev(b.size() + 1), cur(b.size() + 1);
            for (std::size_t j = 0; j <= b.size(); ++j) prev[j] = j;
            for (std::size_t i = 1; i <= a.size(); ++i) {
                cur[0] = i;
                for (std::size_t j = 1; j <= b.size(); ++j)
                    cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1)});
                std::swap(prev, cur);
            }
            return prev[b.size()];
        };
        std::vector<std::string> candidates;
        for (Ctx* c = ctx; c; c = c->lambda ? c->parent : nullptr) {
            for (auto& sc : c->scopes) for (auto& [n, id] : sc) { (void)id; candidates.push_back(n); }
            if (!c->lambda) break;
        }
        for (auto& [n, i] : fn_index) { (void)i; candidates.push_back(n); }
        for (auto& [n, i] : const_index) { (void)i; candidates.push_back(n); }
        for (auto& [n, b] : builtin_fns) { (void)b; candidates.push_back(n); }
        std::string best;
        std::size_t best_d = name.size() <= 3 ? 1 : 2;
        for (auto& c : candidates) {
            const std::size_t d = distance(name, c);
            if (d <= best_d && c != name) { best = c; best_d = d; }
        }
        return best.empty() ? std::string{} : "did you mean '" + best + "'?";
    }

    TypeP binary(Expr& e) {
        const std::string& op = e.op;
        if (op == "==" || op == "!=") {
            TypeP l = expr(*e.left, nullptr);
            TypeP r = expr(*e.right, l->kind == TK::Null ? nullptr : l);
            if (l->kind == TK::Null && !is_error(r)) { if (r->kind == TK::Optional) e.left->type = r; l = r; }
            if (r->kind == TK::Null && !is_error(l) && l->kind == TK::Optional) { e.right->type = l; r = l; }
            if (is_error(l) || is_error(r)) return set(e, T.bool_t());
            if (r->kind == TK::Null || l->kind == TK::Null) {
                err(e.span, "only optional values can be compared with null; " + type_name(l->kind == TK::Null ? r : l) + " is never null");
                return set(e, T.bool_t());
            }
            if (!(assignable(r, l) || assignable(l, r))) {
                err(e.span, "cannot compare " + type_name(l) + " with " + type_name(r),
                    (is_numeric(l) && is_numeric(r)) ? "convert one side with float(...) or int(...)" : "");
            } else if (!comparable_eq(l) || !comparable_eq(r)) {
                err(e.span, "values of type " + type_name(l) + " cannot be compared for equality");
            }
            return set(e, T.bool_t());
        }
        TypeP l = expr(*e.left, nullptr);
        TypeP r = expr(*e.right, l);
        if (op == "<" || op == "<=" || op == ">" || op == ">=") {
            if (is_error(l) || is_error(r)) return set(e, T.bool_t());
            if (l != r || !(l->kind == TK::Int || l->kind == TK::Float || l->kind == TK::String))
                err(e.span, "operator '" + op + "' cannot compare " + type_name(l) + " and " + type_name(r),
                    l != r && is_numeric(l) && is_numeric(r) ? "convert one side with float(...) or int(...)" : "ordering is defined for Int, Float, and String");
            return set(e, T.bool_t());
        }
        if (op == "%" && !is_error(l) && l->kind == TK::String) {
            err(e.span, "operator '%' cannot be applied to String"); return set(e, T.error_t());
        }
        if (op != "+" && !is_error(l) && !is_error(r) && l->kind == TK::String && r->kind == TK::String) {
            err(e.span, "operator '" + op + "' cannot be applied to strings"); return set(e, T.error_t());
        }
        return set(e, arith_result(op, l, r, e.span));
    }

    // ---- calls
    void arity(Expr& e, std::size_t got, std::size_t want, const std::string& what) {
        if (got != want)
            err(e.span, what + " expects " + std::to_string(want) + " argument" + (want == 1 ? "" : "s") + ", but " +
                            std::to_string(got) + (got == 1 ? " was" : " were") + " given");
    }
    void check_args(Expr& e, const std::vector<TypeP>& params, const std::string& what, std::size_t offset = 0) {
        arity(e, e.args.size(), params.size(), what);
        for (std::size_t i = 0; i < e.args.size(); ++i) {
            TypeP want = i < params.size() ? params[i] : nullptr;
            TypeP got = expr(*e.args[i], want);
            if (want) require(*e.args[i], got, want, "argument " + std::to_string(i + 1 + offset) + " of " + what);
        }
    }

    TypeP call(Expr& e, TypeP expected) {
        (void)expected;
        Expr& callee = *e.left;
        if (callee.kind == Expr::Kind::Ident) {
            const int local = ctx ? lookup_in(ctx, callee.text) : -1;
            if (local < 0) {
                if (auto it = fn_index.find(callee.text); it != fn_index.end()) {
                    const FnInfo f = P.fns[static_cast<std::size_t>(it->second)];
                    callee.ref = RefKind::Function; callee.ref_id = it->second;
                    use(callee.span, fn_def[static_cast<std::size_t>(it->second)]);
                    e.ref = RefKind::Function; e.ref_id = it->second;
                    check_args(e, f.params, "'" + f.name + "'");
                    return set(e, f.ret);
                }
                if (auto it = builtin_fns.find(callee.text); it != builtin_fns.end()) {
                    e.ref = RefKind::Builtin; e.ref_id = static_cast<int>(it->second);
                    callee.ref = RefKind::Builtin;
                    return set(e, builtin_free(e, it->second));
                }
                if (struct_index.count(callee.text)) {
                    err(callee.span, "'" + callee.text + "' is a struct; create values with a literal",
                        "example: " + callee.text + " { field: value }");
                    for (auto& a : e.args) expr(*a, nullptr);
                    return set(e, T.error_t());
                }
            }
        }
        TypeP ft = expr(callee, nullptr);
        if (is_error(ft)) { for (auto& a : e.args) expr(*a, nullptr); return set(e, ft); }
        if (ft->kind != TK::Fn) {
            err(callee.span, "cannot call a value of type " + type_name(ft));
            for (auto& a : e.args) expr(*a, nullptr);
            return set(e, T.error_t());
        }
        if (callee.ref == RefKind::Function) {
            e.ref = RefKind::Function; e.ref_id = callee.ref_id;
        }
        check_args(e, ft->params, "this function");
        return set(e, ft->a);
    }

    TypeP builtin_free(Expr& e, Builtin b) {
        auto args_any = [&]() { std::vector<TypeP> ts; for (auto& a : e.args) ts.push_back(expr(*a, nullptr)); return ts; };
        const std::string name = std::string("'") + builtin_name(b) + "'";
        switch (b) {
            case Builtin::Print: case Builtin::Eprint: case Builtin::Str: {
                auto ts = args_any();
                arity(e, ts.size(), 1, name);
                if (ts.size() == 1 && !is_error(ts[0]) && !printable(ts[0]))
                    err(e.args[0]->span, "cannot print a value of type " + type_name(ts[0]));
                return b == Builtin::Str ? T.string_t() : T.void_t();
            }
            case Builtin::Len: {
                auto ts = args_any();
                arity(e, ts.size(), 1, name);
                if (ts.size() == 1 && !is_error(ts[0]) && ts[0]->kind != TK::String && ts[0]->kind != TK::Array && ts[0]->kind != TK::Map)
                    err(e.args[0]->span, "len() expects a String, array, or map, found " + type_name(ts[0]));
                return T.int_t();
            }
            case Builtin::ToInt: case Builtin::ToFloat: {
                auto ts = args_any();
                arity(e, ts.size(), 1, name);
                if (ts.size() == 1 && !is_error(ts[0]) && !is_numeric(ts[0])) {
                    err(e.args[0]->span, std::string(builtin_name(b)) + "() expects Int or Float, found " + type_name(ts[0]),
                        ts[0]->kind == TK::String ? std::string("use parse_") + (b == Builtin::ToInt ? "int" : "float") + "(text), which returns null for invalid input" : "");
                }
                return b == Builtin::ToInt ? T.int_t() : T.float_t();
            }
            case Builtin::ParseInt: check_args(e, {T.string_t()}, name); return T.optional(T.int_t());
            case Builtin::ParseFloat: check_args(e, {T.string_t()}, name); return T.optional(T.float_t());
            case Builtin::Sqrt: case Builtin::Floor: case Builtin::Ceil: case Builtin::Round: case Builtin::Sin: case Builtin::Cos:
                check_args(e, {T.float_t()}, name); return T.float_t();
            case Builtin::Pow: check_args(e, {T.float_t(), T.float_t()}, name); return T.float_t();
            case Builtin::Abs: {
                auto ts = args_any();
                arity(e, ts.size(), 1, name);
                if (ts.size() == 1 && !is_error(ts[0]) && !is_numeric(ts[0])) { err(e.args[0]->span, "abs() expects Int or Float"); return T.error_t(); }
                return ts.empty() ? T.error_t() : ts[0];
            }
            case Builtin::Min: case Builtin::Max: {
                auto ts = args_any();
                arity(e, ts.size(), 2, name);
                if (ts.size() == 2 && !is_error(ts[0]) && !is_error(ts[1])) {
                    if (ts[0] != ts[1] || !is_numeric(ts[0])) {
                        err(e.span, std::string(builtin_name(b)) + "() expects two Ints or two Floats, found " + type_name(ts[0]) + " and " + type_name(ts[1]));
                        return T.error_t();
                    }
                    return ts[0];
                }
                return T.error_t();
            }
            case Builtin::Assert: {
                if (e.args.size() == 1) check_args(e, {T.bool_t()}, name);
                else check_args(e, {T.bool_t(), T.string_t()}, name);
                return T.void_t();
            }
            case Builtin::Panic: check_args(e, {T.string_t()}, name); return T.void_t();
            case Builtin::Exit: check_args(e, {T.int_t()}, name); return T.void_t();
            case Builtin::Input: check_args(e, {}, name); return T.optional(T.string_t());
            case Builtin::ReadFile: check_args(e, {T.string_t()}, name); return T.optional(T.string_t());
            case Builtin::WriteFile: check_args(e, {T.string_t(), T.string_t()}, name); return T.bool_t();
            case Builtin::Args: check_args(e, {}, name); return T.array(T.string_t());
            case Builtin::Clock: check_args(e, {}, name); return T.float_t();
            case Builtin::Env: check_args(e, {T.string_t()}, name); return T.optional(T.string_t());
            default: break;
        }
        return T.error_t();
    }

    bool type_name_ref(Expr& e, int& struct_id, int& enum_id) {
        struct_id = enum_id = -1;
        if (e.kind != Expr::Kind::Ident) return false;
        if (ctx && !ctx->const_ctx && lookup_in(ctx, e.text) >= 0) return false;
        if (auto it = struct_index.find(e.text); it != struct_index.end()) {
            struct_id = it->second; e.ref = RefKind::Type; e.type_id = it->second;
            use(e.span, struct_def[static_cast<std::size_t>(it->second)]);
            return true;
        }
        if (auto it = enum_index.find(e.text); it != enum_index.end()) {
            enum_id = it->second; e.ref = RefKind::Type; e.type_id = it->second;
            use(e.span, enum_def[static_cast<std::size_t>(it->second)]);
            return true;
        }
        return false;
    }

    TypeP method_call(Expr& e, TypeP expected) {
        int sid, eid;
        if (type_name_ref(*e.left, sid, eid)) {
            std::map<std::string, int>* methods = sid >= 0 ? &P.structs[static_cast<std::size_t>(sid)].methods
                                                           : &P.enums[static_cast<std::size_t>(eid)].methods;
            const std::string tname = sid >= 0 ? P.structs[static_cast<std::size_t>(sid)].name : P.enums[static_cast<std::size_t>(eid)].name;
            if (eid >= 0) {
                auto& en = P.enums[static_cast<std::size_t>(eid)];
                for (std::size_t v = 0; v < en.variants.size(); ++v) {
                    if (en.variants[v].name != e.text) continue;
                    e.kind = Expr::Kind::EnumCase; e.type_id = eid; e.variant = static_cast<int>(v);
                    use(e.span, variant_def[static_cast<std::size_t>(eid)][v]);
                    if (en.variants[v].payload.empty()) {
                        err(e.span, "variant '" + tname + "." + e.text + "' has no payload", "write it without parentheses: " + tname + "." + e.text);
                        for (auto& a : e.args) expr(*a, nullptr);
                    } else {
                        check_args(e, en.variants[v].payload, "variant '" + tname + "." + e.text + "'");
                    }
                    return set(e, en.type);
                }
            }
            auto it = methods->find(e.text);
            if (it == methods->end()) {
                err(e.span, "type '" + tname + "' has no " + (eid >= 0 ? "variant or " : "") + "static method named '" + e.text + "'");
                for (auto& a : e.args) expr(*a, nullptr);
                return set(e, T.error_t());
            }
            const FnInfo f = P.fns[static_cast<std::size_t>(it->second)];
            use(e.span, fn_def[static_cast<std::size_t>(it->second)]);
            if (f.has_self) {
                err(e.span, "'" + f.qualified + "' is an instance method; call it on a value", "example: value." + e.text + "(...)");
                for (auto& a : e.args) expr(*a, nullptr);
                return set(e, f.ret);
            }
            e.ref = RefKind::Function; e.ref_id = it->second;
            check_args(e, f.params, "'" + f.qualified + "'");
            return set(e, f.ret);
        }

        TypeP rt = expr(*e.left, nullptr);
        P.member_sites.push_back({e.span, rt});
        if (is_error(rt)) { for (auto& a : e.args) expr(*a, nullptr); return set(e, rt); }

        if (rt->kind == TK::Struct || rt->kind == TK::Enum) {
            auto& methods = rt->kind == TK::Struct ? P.structs[static_cast<std::size_t>(rt->decl)].methods
                                                   : P.enums[static_cast<std::size_t>(rt->decl)].methods;
            auto it = methods.find(e.text);
            if (it != methods.end()) {
                const FnInfo f = P.fns[static_cast<std::size_t>(it->second)];
                use(e.span, fn_def[static_cast<std::size_t>(it->second)]);
                if (!f.has_self) {
                    err(e.span, "'" + f.qualified + "' is a static method; call it on the type", "example: " + type_name(rt) + "." + e.text + "(...)");
                }
                e.ref = RefKind::Function; e.ref_id = it->second;
                if (f.self_mut) {
                    e.place_mutating = true;
                    check_mutating_receiver(e);
                    e.temp_slot = ctx->next_slot; ctx->next_slot += 8 + static_cast<int>(f.params.size());
                }
                check_args(e, f.params, "'" + f.qualified + "'");
                return set(e, f.ret);
            }
            if (rt->kind == TK::Struct) {
                auto& st = P.structs[static_cast<std::size_t>(rt->decl)];
                for (std::size_t i = 0; i < st.field_names.size(); ++i) {
                    if (st.field_names[i] == e.text && st.field_types[i]->kind == TK::Fn) {
                        // calling a function stored in a field: rewrite as Call(Field)
                        auto fld = std::make_unique<Expr>();
                        fld->kind = Expr::Kind::Field; fld->span = e.span; fld->text = e.text;
                        fld->left = std::move(e.left); fld->field_index = static_cast<int>(i); fld->type = st.field_types[i];
                        use(e.span, field_def[static_cast<std::size_t>(rt->decl)][i]);
                        e.kind = Expr::Kind::Call; e.left = std::move(fld);
                        check_args(e, st.field_types[i]->params, "field '" + e.left->text + "'");
                        return set(e, st.field_types[i]->a);
                    }
                }
            }
            err(e.span, "type " + type_name(rt) + " has no method named '" + e.text + "'", member_hint(rt, e.text));
            for (auto& a : e.args) expr(*a, nullptr);
            return set(e, T.error_t());
        }
        return set(e, builtin_method(e, rt, expected));
    }

    std::string member_hint(TypeP t, const std::string& name) {
        auto ms = members_of(P, t);
        std::string best;
        for (auto& m : ms) {
            if (m.name.find(name) != std::string::npos || name.find(m.name) != std::string::npos) { best = m.name; break; }
        }
        if (!best.empty()) return "did you mean '" + best + "'?";
        if (ms.empty()) return {};
        std::string all;
        for (std::size_t i = 0; i < ms.size() && i < 12; ++i) all += (i ? ", " : "") + ms[i].name;
        return "available: " + all;
    }

    void check_mutating_receiver(Expr& e) {
        Expr& r = *e.left;
        if (r.kind == Expr::Kind::Ident || r.kind == Expr::Kind::Field || r.kind == Expr::Kind::Index) {
            if (r.kind == Expr::Kind::Index && r.left->type && r.left->type->kind == TK::Map) {
                err(r.span, "map entries cannot be modified in place",
                    "read the value, change it, and store it back: var v = m[k] ?" "? default; ...; m[k] = v");
                return;
            }
            check_place(r, false);
        } else {
            err(r.span, "'" + e.text + "' modifies its receiver, but this value is temporary",
                "store it in a 'var' first");
        }
    }

    TypeP builtin_method(Expr& e, TypeP rt, TypeP expected) {
        (void)expected;
        auto pick = [&](Builtin b) { e.ref = RefKind::Builtin; e.ref_id = static_cast<int>(b); };
        const std::string& m = e.text;
        const std::string what = "'" + m + "'";
        if (rt->kind == TK::String) {
            static const std::unordered_map<std::string, Builtin> table = {
                {"len", Builtin::StrLen}, {"contains", Builtin::StrContains}, {"starts_with", Builtin::StrStartsWith},
                {"ends_with", Builtin::StrEndsWith}, {"find", Builtin::StrFind}, {"slice", Builtin::StrSlice},
                {"split", Builtin::StrSplit}, {"trim", Builtin::StrTrim}, {"upper", Builtin::StrUpper},
                {"lower", Builtin::StrLower}, {"replace", Builtin::StrReplace}, {"chars", Builtin::StrChars},
                {"repeat", Builtin::StrRepeat}};
            auto it = table.find(m);
            if (it == table.end()) { unknown_method(e, rt); return T.error_t(); }
            pick(it->second);
            TypeP S = T.string_t();
            switch (it->second) {
                case Builtin::StrLen: check_args(e, {}, what); return T.int_t();
                case Builtin::StrContains: case Builtin::StrStartsWith: case Builtin::StrEndsWith: check_args(e, {S}, what); return T.bool_t();
                case Builtin::StrFind: check_args(e, {S}, what); return T.optional(T.int_t());
                case Builtin::StrSlice: check_args(e, {T.int_t(), T.int_t()}, what); return S;
                case Builtin::StrSplit: check_args(e, {S}, what); return T.array(S);
                case Builtin::StrTrim: case Builtin::StrUpper: case Builtin::StrLower: check_args(e, {}, what); return S;
                case Builtin::StrReplace: check_args(e, {S, S}, what); return S;
                case Builtin::StrChars: check_args(e, {}, what); return T.array(S);
                case Builtin::StrRepeat: check_args(e, {T.int_t()}, what); return S;
                default: break;
            }
            return T.error_t();
        }
        if (rt->kind == TK::Array) {
            static const std::unordered_map<std::string, Builtin> table = {
                {"len", Builtin::ArrLen}, {"push", Builtin::ArrPush}, {"pop", Builtin::ArrPop}, {"insert", Builtin::ArrInsert},
                {"remove", Builtin::ArrRemove}, {"clear", Builtin::ArrClear}, {"contains", Builtin::ArrContains},
                {"index_of", Builtin::ArrIndexOf}, {"slice", Builtin::ArrSlice}, {"reversed", Builtin::ArrReversed},
                {"sort", Builtin::ArrSort}, {"join", Builtin::ArrJoin}, {"first", Builtin::ArrFirst}, {"last", Builtin::ArrLast},
                {"map", Builtin::ArrMap}, {"filter", Builtin::ArrFilter}};
            auto it = table.find(m);
            if (it == table.end()) { unknown_method(e, rt); return T.error_t(); }
            pick(it->second);
            TypeP E = rt->a;
            if (builtin_mutates(it->second)) {
                e.place_mutating = true;
                check_mutating_receiver(e);
                e.temp_slot = ctx->next_slot; ctx->next_slot += 8 + 2;
            }
            switch (it->second) {
                case Builtin::ArrLen: check_args(e, {}, what); return T.int_t();
                case Builtin::ArrPush: check_args(e, {E}, what); return T.void_t();
                case Builtin::ArrPop: check_args(e, {}, what); return T.optional(E);
                case Builtin::ArrInsert: check_args(e, {T.int_t(), E}, what); return T.void_t();
                case Builtin::ArrRemove: check_args(e, {T.int_t()}, what); return E;
                case Builtin::ArrClear: check_args(e, {}, what); return T.void_t();
                case Builtin::ArrContains: case Builtin::ArrIndexOf:
                    if (!comparable_eq(E)) err(e.span, "elements of type " + type_name(E) + " cannot be compared for equality");
                    check_args(e, {E}, what);
                    return it->second == Builtin::ArrContains ? T.bool_t() : T.optional(T.int_t());
                case Builtin::ArrSlice: check_args(e, {T.int_t(), T.int_t()}, what); return rt;
                case Builtin::ArrReversed: check_args(e, {}, what); return rt;
                case Builtin::ArrSort:
                    if (E->kind != TK::Int && E->kind != TK::Float && E->kind != TK::String)
                        err(e.span, "sort() requires elements of type Int, Float, or String, found " + type_name(E));
                    check_args(e, {}, what); return T.void_t();
                case Builtin::ArrJoin:
                    if (E->kind != TK::String) err(e.span, "join() requires an array of String, found " + type_name(rt),
                                                   "convert elements first: xs.map(fn(x) => str(x)).join(\", \")");
                    check_args(e, {T.string_t()}, what); return T.string_t();
                case Builtin::ArrFirst: case Builtin::ArrLast: check_args(e, {}, what); return T.optional(E);
                case Builtin::ArrMap: {
                    arity(e, e.args.size(), 1, what);
                    if (e.args.empty()) return T.error_t();
                    TypeP ft = expr(*e.args[0], T.fn({E}, nullptr_ret()));
                    if (is_error(ft)) return T.error_t();
                    if (ft->kind != TK::Fn || ft->params.size() != 1 || ft->params[0] != E || ft->a->kind == TK::Void) {
                        err(e.args[0]->span, "map() expects a function from " + type_name(E) + " to a value, found " + type_name(ft));
                        return T.error_t();
                    }
                    return T.array(ft->a);
                }
                case Builtin::ArrFilter: {
                    arity(e, e.args.size(), 1, what);
                    if (e.args.empty()) return T.error_t();
                    TypeP want = T.fn({E}, T.bool_t());
                    TypeP ft = expr(*e.args[0], want);
                    require(*e.args[0], ft, want, "argument of 'filter'");
                    return rt;
                }
                default: break;
            }
            return T.error_t();
        }
        if (rt->kind == TK::Map) {
            static const std::unordered_map<std::string, Builtin> table = {
                {"len", Builtin::MapLen}, {"get", Builtin::MapGet}, {"contains", Builtin::MapContains},
                {"remove", Builtin::MapRemove}, {"keys", Builtin::MapKeys}, {"values", Builtin::MapValues}};
            auto it = table.find(m);
            if (it == table.end()) { unknown_method(e, rt); return T.error_t(); }
            pick(it->second);
            if (builtin_mutates(it->second)) {
                e.place_mutating = true;
                check_mutating_receiver(e);
                e.temp_slot = ctx->next_slot; ctx->next_slot += 8 + 2;
            }
            switch (it->second) {
                case Builtin::MapLen: check_args(e, {}, what); return T.int_t();
                case Builtin::MapGet: check_args(e, {rt->a}, what); return T.optional(rt->b);
                case Builtin::MapContains: check_args(e, {rt->a}, what); return T.bool_t();
                case Builtin::MapRemove: check_args(e, {rt->a}, what); return T.optional(rt->b);
                case Builtin::MapKeys: check_args(e, {}, what); return T.array(rt->a);
                case Builtin::MapValues: check_args(e, {}, what); return T.array(rt->b);
                default: break;
            }
            return T.error_t();
        }
        unknown_method(e, rt);
        return T.error_t();
    }
    TypeP nullptr_ret() { return T.error_t(); }

    void unknown_method(Expr& e, TypeP rt) {
        std::string help = member_hint(rt, e.text);
        if (rt->kind == TK::Optional) help = "the value may be null; unwrap it first with 'if let' or '?" "?'";
        err(e.span, type_name(rt) + " has no method named '" + e.text + "'", help);
        for (auto& a : e.args) expr(*a, nullptr);
    }

    TypeP field(Expr& e) {
        int sid, eid;
        if (type_name_ref(*e.left, sid, eid)) {
            if (eid >= 0) {
                auto& en = P.enums[static_cast<std::size_t>(eid)];
                for (std::size_t v = 0; v < en.variants.size(); ++v) {
                    if (en.variants[v].name != e.text) continue;
                    e.kind = Expr::Kind::EnumCase; e.type_id = eid; e.variant = static_cast<int>(v);
                    use(e.span, variant_def[static_cast<std::size_t>(eid)][v]);
                    if (!en.variants[v].payload.empty())
                        err(e.span, "variant '" + en.name + "." + e.text + "' needs " + std::to_string(en.variants[v].payload.size()) + " payload value(s)",
                            "example: " + en.name + "." + e.text + "(...)");
                    return set(e, en.type);
                }
                err(e.span, "enum '" + en.name + "' has no variant named '" + e.text + "'");
                return set(e, T.error_t());
            }
            err(e.span, "'" + e.left->text + "." + e.text + "' is not a value", "static methods are called with parentheses");
            return set(e, T.error_t());
        }
        TypeP t = expr(*e.left, nullptr);
        P.member_sites.push_back({e.span, t});
        if (is_error(t)) return set(e, t);
        if (t->kind == TK::Struct) {
            auto& st = P.structs[static_cast<std::size_t>(t->decl)];
            for (std::size_t i = 0; i < st.field_names.size(); ++i) {
                if (st.field_names[i] == e.text) {
                    e.field_index = static_cast<int>(i);
                    use(e.span, field_def[static_cast<std::size_t>(t->decl)][i]);
                    return set(e, st.field_types[i]);
                }
            }
            if (st.methods.count(e.text)) {
                err(e.span, "'" + e.text + "' is a method; call it with parentheses", "example: value." + e.text + "()");
                return set(e, T.error_t());
            }
        }
        std::string help = member_hint(t, e.text);
        if (t->kind == TK::Optional) help = "the value may be null; unwrap it first with 'if let' or '?" "?'";
        if ((t->kind == TK::String || t->kind == TK::Array || t->kind == TK::Map) && e.text == "len") help = "use the method call: value.len()";
        err(e.span, type_name(t) + " has no field named '" + e.text + "'", help);
        return set(e, T.error_t());
    }

    TypeP index(Expr& e) {
        TypeP t = expr(*e.left, nullptr);
        if (is_error(t)) { expr(*e.right, nullptr); return set(e, t); }
        if (t->kind == TK::Array) {
            TypeP i = expr(*e.right, T.int_t());
            if (!is_error(i) && i->kind != TK::Int) err(e.right->span, "array index must be Int, found " + type_name(i));
            return set(e, t->a);
        }
        if (t->kind == TK::Map) {
            TypeP k = expr(*e.right, t->a);
            require(*e.right, k, t->a, "map key");
            return set(e, T.optional(t->b));
        }
        expr(*e.right, nullptr);
        if (t->kind == TK::String) {
            err(e.span, "strings cannot be indexed by position", "use text.slice(start, end) or text.chars()");
            return set(e, T.error_t());
        }
        err(e.span, "cannot index into a value of type " + type_name(t));
        return set(e, T.error_t());
    }

    TypeP array_lit(Expr& e, TypeP expected) {
        TypeP elem = expected && expected->kind == TK::Array ? expected->a :
                     (expected && expected->kind == TK::Optional && expected->a->kind == TK::Array ? expected->a->a : nullptr);
        if (e.args.empty()) {
            if (!elem) { err(e.span, "cannot infer the element type of an empty array", "add a type annotation: let items: [Int] = []"); return set(e, T.error_t()); }
            return set(e, T.array(elem));
        }
        for (auto& a : e.args) {
            TypeP t = expr(*a, elem);
            if (!elem) {
                if (t->kind == TK::Null) { err(a->span, "cannot infer an element type from 'null'", "annotate the array: let xs: [Int?] = [...]"); elem = T.error_t(); }
                else if (t->kind == TK::Void) { err(a->span, "arrays cannot contain Void"); elem = T.error_t(); }
                else elem = t;
            } else require(*a, t, elem, "array element");
        }
        return set(e, T.array(elem));
    }

    TypeP map_lit(Expr& e, TypeP expected) {
        TypeP kt = expected && expected->kind == TK::Map ? expected->a : nullptr;
        TypeP vt = expected && expected->kind == TK::Map ? expected->b : nullptr;
        if (e.args.empty()) {
            if (!kt) { err(e.span, "cannot infer the type of an empty map", "add a type annotation: let counts: [String: Int] = [:]"); return set(e, T.error_t()); }
            return set(e, expected);
        }
        for (std::size_t i = 0; i + 1 < e.args.size(); i += 2) {
            TypeP k = expr(*e.args[i], kt);
            TypeP v = expr(*e.args[i + 1], vt);
            if (!kt) {
                kt = k;
                if (!is_error(k) && !is_key_type(k)) { err(e.args[i]->span, "map keys must be Int, String, or Bool, not " + type_name(k)); kt = T.error_t(); }
            } else require(*e.args[i], k, kt, "map key");
            if (!vt) vt = v; else require(*e.args[i + 1], v, vt, "map value");
        }
        if (is_error(kt) || is_error(vt)) return set(e, T.error_t());
        return set(e, T.map(kt, vt));
    }

    TypeP struct_lit(Expr& e) {
        auto it = struct_index.find(e.text);
        if (it == struct_index.end()) {
            err(e.span, enum_index.count(e.text) ? "'" + e.text + "' is an enum; construct a variant like " + e.text + ".Variant"
                                                : "unknown struct '" + e.text + "'");
            for (auto& a : e.args) expr(*a, nullptr);
            return set(e, T.error_t());
        }
        auto& st = P.structs[static_cast<std::size_t>(it->second)];
        e.type_id = it->second;
        use(e.span, struct_def[static_cast<std::size_t>(it->second)]);
        std::vector<bool> seen(st.field_names.size(), false);
        e.indices.clear();
        for (std::size_t i = 0; i < e.args.size(); ++i) {
            const auto& fname = e.field_names[i];
            int fi = -1;
            for (std::size_t j = 0; j < st.field_names.size(); ++j) if (st.field_names[j] == fname) fi = static_cast<int>(j);
            e.indices.push_back(fi);
            if (fi < 0) {
                err(e.field_spans[i], "struct '" + st.name + "' has no field named '" + fname + "'");
                expr(*e.args[i], nullptr);
                continue;
            }
            use(e.field_spans[i], field_def[static_cast<std::size_t>(it->second)][static_cast<std::size_t>(fi)]);
            if (seen[static_cast<std::size_t>(fi)]) err(e.field_spans[i], "field '" + fname + "' is specified more than once");
            seen[static_cast<std::size_t>(fi)] = true;
            TypeP want = st.field_types[static_cast<std::size_t>(fi)];
            TypeP got = expr(*e.args[i], want);
            require(*e.args[i], got, want, "field '" + fname + "'");
        }
        std::string missing;
        for (std::size_t j = 0; j < seen.size(); ++j) if (!seen[j]) missing += (missing.empty() ? "" : ", ") + st.field_names[j];
        if (!missing.empty()) err(e.span, "missing field(s) in '" + st.name + "' literal: " + missing, "every field must be initialized");
        return set(e, st.type);
    }

    TypeP lambda(Expr& e, TypeP expected) {
        FnDecl& f = *e.lambda;
        TypeP exp_fn = expected && expected->kind == TK::Fn ? expected : nullptr;
        FnInfo info;
        info.name = "<closure>"; info.qualified = "<closure>"; info.decl = &f; info.is_lambda = true;
        for (std::size_t i = 0; i < f.params.size(); ++i) {
            TypeP pt;
            if (f.params[i].type) pt = resolve_type(f.params[i].type.get());
            else if (exp_fn && i < exp_fn->params.size()) pt = exp_fn->params[i];
            else { err(f.params[i].span, "cannot infer the type of parameter '" + f.params[i].name + "'", "annotate it: " + f.params[i].name + ": Int"); pt = T.error_t(); }
            info.params.push_back(pt);
        }
        Ctx c; c.parent = ctx; c.lambda = true; c.decl = &f;
        if (f.ret) c.ret = resolve_type(f.ret.get());
        else if (exp_fn && exp_fn->a && exp_fn->a->kind != TK::Error) c.ret = exp_fn->a;
        else { c.infer_ret = true; c.ret = nullptr; }
        Ctx* saved = ctx; ctx = &c;
        push_scope(f.body.close);
        for (std::size_t i = 0; i < f.params.size(); ++i) {
            const int s = declare(f.params[i].name, info.params[i], false, f.params[i].span, true);
            f.params[i].slot = syms[static_cast<std::size_t>(s)].slot;
        }
        block_body(f.body);
        TypeP ret = c.infer_ret ? T.void_t() : c.ret;
        if (ret->kind != TK::Void && !terminates(f.body))
            err(f.body.close, "closure must return a value of type " + type_name(ret) + " on every path");
        pop_scope();
        // captured variables occupy slots after the closure's own locals
        for (auto& cap : c.caps) {
            Sym& s = syms[static_cast<std::size_t>(cap.inner_slot)];
            s.slot = c.next_slot++;
        }
        ctx = saved;
        f.captures.clear();
        for (auto& cap : c.caps) {
            FnDecl::Capture out;
            out.name = cap.name;
            out.inner_slot = syms[static_cast<std::size_t>(cap.inner_slot)].slot;
            // the outer symbol may itself be a capture whose slot was assigned later
            out.outer_slot = syms[static_cast<std::size_t>(cap.outer_kind)].slot;
            out.outer_kind = cap.outer_kind; // symbol id; slots resolved again by fixup_captures
            f.captures.push_back(out);
        }
        f.num_slots = c.next_slot;
        info.ret = ret;
        const int idx = static_cast<int>(P.fns.size());
        f.index = idx;
        P.fns.push_back(info);
        fn_def.push_back(-1);
        lambdas_.push_back(&e);
        return set(e, T.fn(info.params, ret));
    }
    std::vector<Expr*> lambdas_;

public:
    // Capture slots and identifier slots are only final after the enclosing lambda has finished;
    // rewrite them from the symbol table once checking is complete.
    void fixup() {
        std::function<void(Expr&)> fix_expr;
        std::function<void(Block&)> fix_block;
        std::function<void(Stmt&)> fix_stmt;
        fix_expr = [&](Expr& e) {
            if (e.kind == Expr::Kind::Ident && e.ref == RefKind::Local && e.temp_slot >= 0)
                e.ref_id = syms[static_cast<std::size_t>(e.temp_slot)].slot;
            if (e.left) fix_expr(*e.left);
            if (e.right) fix_expr(*e.right);
            for (auto& a : e.args) if (a) fix_expr(*a);
            for (auto& arm : e.arms) {
                if (arm.guard) fix_expr(*arm.guard);
                if (arm.expr) fix_expr(*arm.expr);
                if (arm.block) fix_block(*arm.block);
            }
            if (e.lambda) {
                for (auto& cap : e.lambda->captures) cap.outer_slot = syms[static_cast<std::size_t>(cap.outer_kind)].slot;
                fix_block(e.lambda->body);
            }
        };
        fix_stmt = [&](Stmt& s) {
            if (s.expr) fix_expr(*s.expr);
            if (s.target) fix_expr(*s.target);
            if (s.range_end) fix_expr(*s.range_end);
            fix_block(s.body);
            if (s.else_block) fix_block(*s.else_block);
            if (s.else_if) fix_stmt(*s.else_if);
        };
        fix_block = [&](Block& b) { for (auto& s : b.stmts) fix_stmt(*s); };
        for (auto& m : P.modules) {
            for (auto& f : m->functions) fix_block(f->body);
            for (auto& i : m->impls) for (auto& f : i->methods) fix_block(f->body);
            for (auto& t : m->tests) fix_block(t->body);
            for (auto& s : m->statements) fix_stmt(*s);
        }
    }

private:
    // ---- match
    TypeP match_expr(Expr& e, TypeP expected) {
        TypeP st = expr(*e.left, nullptr);
        e.temp_slot = ctx->next_slot++;
        bool any_block = false;
        TypeP result = nullptr;
        bool result_error = false;
        for (auto& arm : e.arms) {
            push_scope(arm.block ? arm.block->close : arm.span);
            pattern(*arm.pattern, st);
            if (arm.guard) {
                TypeP g = expr(*arm.guard, T.bool_t());
                if (!is_error(g) && g->kind != TK::Bool) err(arm.guard->span, "match guard must be Bool, found " + type_name(g));
            }
            if (arm.block) {
                any_block = true;
                block_body(*arm.block);
            } else {
                TypeP t = expr(*arm.expr, result ? result : expected);
                if (is_error(t)) result_error = true;
                else if (!result) { if (t->kind != TK::Null) result = t; }
                else if (!assignable(t, result)) {
                    if (assignable(result, t)) result = t;
                    else { err(arm.expr->span, "match arms have different types: " + type_name(result) + " and " + type_name(t)); result_error = true; }
                }
            }
            pop_scope();
        }
        if (!is_error(st)) exhaustiveness(e, st);
        if (any_block) {
            if (expected && expected->kind != TK::Void && !is_error(expected)) {
                err(e.span, "a match used as a value cannot have block arms", "use expressions for every arm, or assign inside each block");
                return set(e, T.error_t());
            }
            return set(e, T.void_t());
        }
        if (result_error) return set(e, T.error_t());
        if (!result) result = expected ? expected : T.void_t();
        if (expected && assignable(result, expected)) result = expected;
        return set(e, result);
    }

    void pattern(Pattern& p, TypeP t) {
        p.type = t;
        if (is_error(t)) {
            if (p.kind == Pattern::Kind::Binding) {
                const int id = declare(p.name, T.error_t(), false, p.span);
                syms[static_cast<std::size_t>(id)].used = true;
                p.slot = syms[static_cast<std::size_t>(id)].slot;
            }
            for (auto& sp : p.subpatterns) pattern(*sp, T.error_t());
            return;
        }
        switch (p.kind) {
            case Pattern::Kind::Wildcard: return;
            case Pattern::Kind::Binding: {
                if (t->kind == TK::Enum) {
                    auto& en = P.enums[static_cast<std::size_t>(t->decl)];
                    for (std::size_t v = 0; v < en.variants.size(); ++v) {
                        if (en.variants[v].name == p.name) {
                            p.kind = Pattern::Kind::Variant;
                            return pattern(p, t);
                        }
                    }
                }
                const int id = declare(p.name, t, false, p.span);
                p.slot = syms[static_cast<std::size_t>(id)].slot;
                return;
            }
            case Pattern::Kind::Int:
                if (t->kind != TK::Int) err(p.span, "integer pattern cannot match a value of type " + type_name(t));
                return;
            case Pattern::Kind::String:
                if (t->kind != TK::String) err(p.span, "string pattern cannot match a value of type " + type_name(t));
                return;
            case Pattern::Kind::Bool:
                if (t->kind != TK::Bool) err(p.span, "Bool pattern cannot match a value of type " + type_name(t));
                return;
            case Pattern::Kind::Null:
                if (t->kind != TK::Optional) err(p.span, "'null' pattern requires an optional value, found " + type_name(t));
                return;
            case Pattern::Kind::Variant: {
                if (t->kind != TK::Enum) { err(p.span, "variant pattern '" + p.name + "' cannot match a value of type " + type_name(t)); return; }
                auto& en = P.enums[static_cast<std::size_t>(t->decl)];
                if (!p.enum_name.empty() && p.enum_name != en.name) {
                    err(p.span, "pattern names enum '" + p.enum_name + "' but the value is " + en.name); return;
                }
                for (std::size_t v = 0; v < en.variants.size(); ++v) {
                    if (en.variants[v].name != p.name) continue;
                    p.variant_index = static_cast<int>(v);
                    use(p.span, variant_def[static_cast<std::size_t>(t->decl)][v]);
                    auto& payload = en.variants[v].payload;
                    if (p.subpatterns.size() != payload.size()) {
                        err(p.span, "variant '" + p.name + "' has " + std::to_string(payload.size()) + " payload value(s), but the pattern has " +
                                        std::to_string(p.subpatterns.size()));
                        for (auto& sp : p.subpatterns) pattern(*sp, T.error_t());
                        return;
                    }
                    for (std::size_t i = 0; i < payload.size(); ++i) pattern(*p.subpatterns[i], payload[i]);
                    return;
                }
                err(p.span, "enum '" + en.name + "' has no variant named '" + p.name + "'");
                for (auto& sp : p.subpatterns) pattern(*sp, T.error_t());
                return;
            }
        }
    }

    // Pattern usefulness (Maranget, "Warnings for pattern matching", JFP 2007), specialised to
    // KuroScript's constructors: enum variants, Bool, null, and literal Int/String values.
    struct Ctor { int kind = 0; std::int64_t i = 0; std::string s; }; // 0 variant(i), 1 bool(i), 2 null, 3 int, 4 string
    using Row = std::vector<const Pattern*>;

    static bool is_wild(const Pattern* p) { return !p || p->kind == Pattern::Kind::Wildcard || p->kind == Pattern::Kind::Binding; }
    static bool head(const Pattern* p, Ctor& c) {
        if (is_wild(p)) return false;
        switch (p->kind) {
            case Pattern::Kind::Variant: c.kind = 0; c.i = p->variant_index; return true;
            case Pattern::Kind::Bool: c.kind = 1; c.i = p->bool_value ? 1 : 0; return true;
            case Pattern::Kind::Null: c.kind = 2; return true;
            case Pattern::Kind::Int: c.kind = 3; c.i = p->int_value; return true;
            case Pattern::Kind::String: c.kind = 4; c.s = p->string_value; return true;
            default: return false;
        }
    }
    static bool same(const Ctor& a, const Ctor& b) { return a.kind == b.kind && a.i == b.i && a.s == b.s; }
    std::size_t ctor_arity(const Ctor& c, TypeP t) const {
        if (c.kind == 0 && t && t->kind == TK::Enum) return P.enums[static_cast<std::size_t>(t->decl)].variants[static_cast<std::size_t>(c.i)].payload.size();
        return 0;
    }
    std::vector<TypeP> ctor_types(const Ctor& c, TypeP t) const {
        if (c.kind == 0 && t && t->kind == TK::Enum) return P.enums[static_cast<std::size_t>(t->decl)].variants[static_cast<std::size_t>(c.i)].payload;
        return {};
    }
    bool complete_signature(const std::vector<Ctor>& seen, TypeP t, std::vector<Ctor>& all) const {
        all.clear();
        if (!t) return false;
        if (t->kind == TK::Enum) {
            for (std::size_t v = 0; v < P.enums[static_cast<std::size_t>(t->decl)].variants.size(); ++v) { Ctor c; c.kind = 0; c.i = static_cast<std::int64_t>(v); all.push_back(c); }
        } else if (t->kind == TK::Bool) {
            Ctor f; f.kind = 1; f.i = 0; Ctor tr; tr.kind = 1; tr.i = 1; all = {f, tr};
        } else return false;
        for (auto& c : all) {
            bool found = false;
            for (auto& s : seen) if (same(s, c)) found = true;
            if (!found) return false;
        }
        return true;
    }
    static std::vector<Row> specialize(const std::vector<Row>& m, const Ctor& c, std::size_t arity) {
        std::vector<Row> out;
        for (auto& row : m) {
            Ctor h;
            if (is_wild(row[0])) {
                Row r(arity, nullptr);
                r.insert(r.end(), row.begin() + 1, row.end());
                out.push_back(std::move(r));
            } else if (head(row[0], h) && same(h, c)) {
                Row r;
                for (auto& sp : row[0]->subpatterns) r.push_back(sp.get());
                while (r.size() < arity) r.push_back(nullptr);
                r.insert(r.end(), row.begin() + 1, row.end());
                out.push_back(std::move(r));
            }
        }
        return out;
    }
    static std::vector<Row> default_matrix(const std::vector<Row>& m) {
        std::vector<Row> out;
        for (auto& row : m) if (is_wild(row[0])) out.emplace_back(row.begin() + 1, row.end());
        return out;
    }
    bool useful(const std::vector<Row>& m, const Row& q, const std::vector<TypeP>& types, int depth = 0) const {
        if (depth > 64) return false;
        if (q.empty()) return m.empty();
        TypeP t = types.empty() ? nullptr : types[0];
        std::vector<TypeP> rest(types.begin() + (types.empty() ? 0 : 1), types.end());
        Ctor c;
        if (head(q[0], c)) {
            auto sub = ctor_types(c, t);
            sub.insert(sub.end(), rest.begin(), rest.end());
            Row q2;
            for (auto& sp : q[0]->subpatterns) q2.push_back(sp.get());
            while (q2.size() < ctor_arity(c, t)) q2.push_back(nullptr);
            q2.insert(q2.end(), q.begin() + 1, q.end());
            return useful(specialize(m, c, ctor_arity(c, t)), q2, sub, depth + 1);
        }
        std::vector<Ctor> seen;
        for (auto& row : m) { Ctor h; if (head(row[0], h)) seen.push_back(h); }
        std::vector<Ctor> all;
        if (complete_signature(seen, t, all)) {
            for (auto& ac : all) {
                const std::size_t ar = ctor_arity(ac, t);
                auto sub = ctor_types(ac, t);
                sub.insert(sub.end(), rest.begin(), rest.end());
                Row q2(ar, nullptr);
                q2.insert(q2.end(), q.begin() + 1, q.end());
                if (useful(specialize(m, ac, ar), q2, sub, depth + 1)) return true;
            }
            return false;
        }
        Row q2(q.begin() + 1, q.end());
        return useful(default_matrix(m), q2, rest, depth + 1);
    }

    void exhaustiveness(Expr& e, TypeP st) {
        std::vector<Row> matrix;
        for (auto& arm : e.arms) {
            Row row{arm.pattern.get()};
            if (!useful(matrix, row, {st})) warn(arm.pattern->span, "unreachable match arm: earlier arms already cover this pattern");
            if (!arm.guard) matrix.push_back(row);
        }
        if (!useful(matrix, Row{nullptr}, {st})) return;
        std::string missing;
        if (st->kind == TK::Enum) {
            auto& en = P.enums[static_cast<std::size_t>(st->decl)];
            for (std::size_t v = 0; v < en.variants.size(); ++v) {
                Ctor c; c.kind = 0; c.i = static_cast<std::int64_t>(v);
                const std::size_t ar = en.variants[v].payload.size();
                if (useful(specialize(matrix, c, ar), Row(ar, nullptr), en.variants[v].payload)) {
                    std::string name = en.variants[v].name;
                    if (ar) { name += "("; for (std::size_t i = 0; i < ar; ++i) name += i ? ", _" : "_"; name += ")"; }
                    missing += (missing.empty() ? "" : ", ") + name;
                }
            }
        } else if (st->kind == TK::Bool) {
            for (int b = 0; b < 2; ++b) {
                Ctor c; c.kind = 1; c.i = b;
                if (useful(specialize(matrix, c, 0), Row{}, {})) missing += (missing.empty() ? "" : ", ") + std::string(b ? "true" : "false");
            }
        } else {
            missing = "_";
        }
        err(e.span, "match is not exhaustive; missing: " + missing, "add the missing arms, or a catch-all arm: _ => ...");
    }
};

} // namespace

bool check_program(Program& program, DiagnosticBag& diags, CheckOptions options) {
    Checker checker(program, diags, options);
    const bool ok = checker.run();
    checker.fixup();
    return ok;
}

std::vector<MemberInfo> members_of(const Program& program, TypeP t) {
    std::vector<MemberInfo> out;
    if (!t) return out;
    auto add_methods = [&](const std::map<std::string, int>& methods) {
        for (auto& [name, idx] : methods) {
            const FnInfo& f = program.fns[static_cast<std::size_t>(idx)];
            if (!f.has_self) continue;
            std::string sig = "fn(";
            for (std::size_t i = 0; i < f.params.size(); ++i) sig += (i ? ", " : "") + f.decl->params[i].name + ": " + type_name(f.params[i]);
            sig += ")";
            if (f.ret->kind != TK::Void) sig += " -> " + type_name(f.ret);
            out.push_back({name, sig, true});
        }
    };
    switch (t->kind) {
        case TK::Struct: {
            auto& st = program.structs[static_cast<std::size_t>(t->decl)];
            for (std::size_t i = 0; i < st.field_names.size(); ++i) out.push_back({st.field_names[i], type_name(st.field_types[i]), false});
            add_methods(st.methods);
            break;
        }
        case TK::Enum: add_methods(program.enums[static_cast<std::size_t>(t->decl)].methods); break;
        case TK::String: {
            static const std::vector<MemberInfo> m = {
                {"len", "fn() -> Int", true}, {"contains", "fn(part: String) -> Bool", true},
                {"starts_with", "fn(prefix: String) -> Bool", true}, {"ends_with", "fn(suffix: String) -> Bool", true},
                {"find", "fn(part: String) -> Int?", true}, {"slice", "fn(start: Int, end: Int) -> String", true},
                {"split", "fn(separator: String) -> [String]", true}, {"trim", "fn() -> String", true},
                {"upper", "fn() -> String", true}, {"lower", "fn() -> String", true},
                {"replace", "fn(from: String, to: String) -> String", true}, {"chars", "fn() -> [String]", true},
                {"repeat", "fn(count: Int) -> String", true}};
            out = m;
            break;
        }
        case TK::Array: {
            const std::string E = type_name(t->a), A = type_name(t);
            out = {{"len", "fn() -> Int", true}, {"push", "fn(value: " + E + ")", true}, {"pop", "fn() -> " + E + "?", true},
                   {"insert", "fn(index: Int, value: " + E + ")", true}, {"remove", "fn(index: Int) -> " + E, true},
                   {"clear", "fn()", true}, {"contains", "fn(value: " + E + ") -> Bool", true},
                   {"index_of", "fn(value: " + E + ") -> Int?", true}, {"slice", "fn(start: Int, end: Int) -> " + A, true},
                   {"reversed", "fn() -> " + A, true}, {"sort", "fn()", true}, {"join", "fn(separator: String) -> String", true},
                   {"first", "fn() -> " + E + "?", true}, {"last", "fn() -> " + E + "?", true},
                   {"map", "fn(transform: fn(" + E + ") -> U) -> [U]", true}, {"filter", "fn(keep: fn(" + E + ") -> Bool) -> " + A, true}};
            break;
        }
        case TK::Map: {
            const std::string K = type_name(t->a), V = type_name(t->b);
            out = {{"len", "fn() -> Int", true}, {"get", "fn(key: " + K + ") -> " + V + "?", true},
                   {"contains", "fn(key: " + K + ") -> Bool", true}, {"remove", "fn(key: " + K + ") -> " + V + "?", true},
                   {"keys", "fn() -> [" + K + "]", true}, {"values", "fn() -> [" + V + "]", true}};
            break;
        }
        default: break;
    }
    return out;
}

} // namespace kuro
