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
        add_tuple_types();
        collect_types();
        resolve_type_members();
        check_uninhabited_types();
        collect_trait_methods();
        collect_functions();
        check_consts();
        for (std::size_t i = 0; i < P.fns.size(); ++i) {
            if (P.fns[i].is_lambda || P.fns[i].instance_of >= 0) continue;
            check_function(static_cast<int>(i));
        }
        check_tests();
        check_main();
        check_instances();
        return !D.has_errors();
    }

private:
    // Tuples `(A, B)` are instances of built-in generic structs `#Tuple2<A, B> { _0: A, _1: B }`
    // (2 to 8 elements). '#' cannot appear in source names, so programs cannot collide with them.
    void add_tuple_types() {
        for (auto& m : P.modules) if (m->file < 0) return; // already added (re-check)
        auto m = std::make_unique<Module>();
        m->file = -1;
        Span none; none.file = -1;
        for (int n = 2; n <= 8; ++n) {
            auto s = std::make_unique<StructDecl>();
            s->name = "#Tuple" + std::to_string(n);
            s->name_span = none;
            for (int i = 0; i < n; ++i) {
                GenericParam g; g.name = "#E" + std::to_string(i); g.span = none;
                s->type_params.push_back(g);
                FieldDecl f; f.name = "_" + std::to_string(i); f.span = none;
                f.type = std::make_unique<TypeExpr>(); f.type->name = g.name; f.type->span = none;
                s->fields.push_back(std::move(f));
            }
            m->structs.push_back(std::move(s));
        }
        P.modules.push_back(std::move(m));
    }
    // A destructuring `let`/`for`: the value must be a tuple of exactly the pattern's shape.
    bool check_shape(Pattern& p, TypeP t) {
        if (is_error(t)) return true;
        if (p.kind == Pattern::Kind::Struct) {
            if (!struct_pattern_fields(p, t)) return false;
            const std::vector<TypeP> fts = P.structs[static_cast<std::size_t>(t->decl)].field_types;
            bool ok = true;
            for (std::size_t i = 0; i < fts.size(); ++i) ok = check_shape(*p.subpatterns[i], fts[i]) && ok;
            return ok;
        }
        if (p.kind != Pattern::Kind::Tuple) return true;
        if (!is_tuple(t)) { err(p.span, "cannot destructure a value of type " + type_name(t) + " as a tuple"); return false; }
        const std::vector<TypeP> elems = P.structs[static_cast<std::size_t>(t->decl)].field_types;
        if (elems.size() != p.subpatterns.size()) {
            err(p.span, "tuple pattern has " + std::to_string(p.subpatterns.size()) + " elements, but the value " + type_name(t) +
                            " has " + std::to_string(elems.size()));
            return false;
        }
        bool ok = true;
        for (std::size_t i = 0; i < elems.size(); ++i) ok = check_shape(*p.subpatterns[i], elems[i]) && ok;
        return ok;
    }
    // Validates `Name { f: p, .. }` against the struct type `t`, then rewrites its fields into
    // declaration order, filling the unnamed ones with `_` (so the backends see a tuple shape).
    bool struct_pattern_fields(Pattern& p, TypeP t) {
        if (!t || t->kind != TK::Struct || is_tuple(t)) {
            err(p.span, "struct pattern '" + p.name + "' cannot match a value of type " + type_name(t));
            return false;
        }
        const StructInfo& s = P.structs[static_cast<std::size_t>(t->decl)];
        const std::string& base = s.base.empty() ? s.name : s.base;
        if (p.name != base) {
            err(p.span, "struct pattern '" + p.name + "' cannot match a value of type " + type_name(t), "the value is a '" + base + "'");
            return false;
        }
        std::vector<PatternP> ordered(s.field_names.size());
        bool ok = true;
        for (std::size_t i = 0; i < p.field_names.size(); ++i) {
            const auto it = std::find(s.field_names.begin(), s.field_names.end(), p.field_names[i]);
            if (it == s.field_names.end()) {
                err(p.subpatterns[i]->span, "struct '" + base + "' has no field named '" + p.field_names[i] + "'");
                ok = false;
                continue;
            }
            auto& slot = ordered[static_cast<std::size_t>(it - s.field_names.begin())];
            if (slot) { err(p.subpatterns[i]->span, "field '" + p.field_names[i] + "' appears twice in the pattern"); ok = false; continue; }
            slot = std::move(p.subpatterns[i]);
        }
        std::string missing;
        for (std::size_t i = 0; i < ordered.size(); ++i) {
            if (ordered[i]) continue;
            if (!p.has_rest) missing += (missing.empty() ? "'" : ", '") + s.field_names[i] + "'";
            ordered[i] = std::make_unique<Pattern>();
            ordered[i]->span = p.span;
        }
        if (!missing.empty() && ok) {
            err(p.span, "struct pattern does not mention field(s) " + missing, "list them, or end the pattern with '..' to ignore the rest");
            ok = false;
        }
        p.subpatterns = std::move(ordered);
        p.field_names = s.field_names;
        return ok;
    }
    // "field 'x'", or "element 1" for a tuple.
    static std::string member_label(const std::string& type, const std::string& field) {
        if ((is_tuple_name(type) || (!type.empty() && type[0] == '(')) && field.size() > 1 && field[0] == '_') return "element " + field.substr(1);
        return "field '" + field + "'";
    }
    static bool is_tuple_name(const std::string& base) { return base.rfind("#Tuple", 0) == 0; }
    bool is_tuple(TypeP t) const {
        return t && t->kind == TK::Struct && is_tuple_name(P.structs[static_cast<std::size_t>(t->decl)].base.empty()
                                                              ? P.structs[static_cast<std::size_t>(t->decl)].name
                                                              : P.structs[static_cast<std::size_t>(t->decl)].base);
    }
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

    // ---- generics (see docs/generics.md)
    // Generic declarations are checked once against their bounds with type parameters as opaque
    // TK::Param types. Every use with concrete type arguments creates an instance: a struct/enum
    // entry with substituted field types, or a copy of the function declaration that is checked
    // again (quietly) with the parameters bound to concrete types. Only instances are lowered.
    using Subst = std::map<int, TypeP>; // type parameter id -> type
    using Names = std::map<std::string, std::pair<TypeP, int>>; // type name -> (type, tooling def)
    enum : unsigned { B_Eq = 1, B_Ord = 2, B_Num = 4, B_Key = 8, B_Show = 16 };
    struct TParam { std::string name; unsigned builtin = 0; std::vector<int> traits; int def = -1; };
    std::vector<TParam> tparams_;
    std::vector<Names> env_;
    struct GenericType { std::vector<TypeP> params; std::map<std::string, int> instances; };
    std::map<std::pair<bool, int>, GenericType> gtypes_; // (is_enum, template index)
    struct GenericFn {
        std::vector<TypeP> owner_params; // bound positionally to the receiver type's arguments
        std::vector<TypeP> own_params;
        FnDecl* pristine = nullptr;      // unchecked copy used for instantiation
        std::map<std::string, int> instances;
        bool checked = false, body_ok = true;
    };
    std::map<int, GenericFn> gfns_;
    std::map<int, Names> fn_env_;
    std::set<const Expr*> ref_ok_;       // `&` arguments that bind to `var` parameters
    std::set<int> quiet_fns_;            // synthesized declarations: no tooling records or lints
    std::map<int, int> inst_depth_;
    std::vector<int> worklist_;
    std::vector<std::pair<bool, int>> pending_fill_;
    struct PendingBound { TypeP param; TypeP arg; Span span; std::string owner; };
    std::vector<PendingBound> pending_bounds_;
    bool types_ready_ = false;
    int quiet_ = 0, abstract_ = 0, depth_ = 0;
    bool depth_reported_ = false;
    std::string inst_name_;
    struct TraitMethod {
        std::string name; bool has_self = false, self_mut = false;
        std::vector<TypeP> params; TypeP ret = nullptr; FnDecl* decl = nullptr; int def = -1; int provided = -1;
    };
    // `supers`: every supertrait, direct or inherited (never the trait itself); `super_builtin`:
    // the built-in traits among them, as bits (Ord also brings Eq and Show).
    struct TraitData {
        std::string name; TraitDecl* decl = nullptr; TypeP self_param = nullptr; std::vector<TraitMethod> methods; int def = -1;
        std::vector<int> supers; unsigned super_builtin = 0;
    };
    std::vector<TraitData> traits_;
    std::unordered_map<std::string, int> trait_index;
    struct TraitImpl { int trait = -1; TypeP target = nullptr; int origin = -1; bool origin_enum = false; std::vector<TypeP> params; ImplDecl* decl = nullptr; };
    std::vector<TraitImpl> impls_;

    int struct_def_of(int sid) const {
        const int o = P.structs[static_cast<std::size_t>(sid)].origin;
        return struct_def[static_cast<std::size_t>(o >= 0 ? o : sid)];
    }
    int enum_def_of(int eid) const {
        const int o = P.enums[static_cast<std::size_t>(eid)].origin;
        return enum_def[static_cast<std::size_t>(o >= 0 ? o : eid)];
    }
    int field_def_of(int sid, std::size_t i) const {
        const int o0 = P.structs[static_cast<std::size_t>(sid)].origin;
        const auto o = static_cast<std::size_t>(o0 >= 0 ? o0 : sid);
        return o < field_def.size() && i < field_def[o].size() ? field_def[o][i] : -1;
    }
    int variant_def_of(int eid, std::size_t v) const {
        const int o0 = P.enums[static_cast<std::size_t>(eid)].origin;
        const auto o = static_cast<std::size_t>(o0 >= 0 ? o0 : eid);
        return o < variant_def.size() && v < variant_def[o].size() ? variant_def[o][v] : -1;
    }
    int origin_of(TypeP t) const {
        if (!t) return -1;
        if (t->kind == TK::Struct) return P.structs[static_cast<std::size_t>(t->decl)].origin;
        if (t->kind == TK::Enum) return P.enums[static_cast<std::size_t>(t->decl)].origin;
        return -1;
    }
    const std::vector<TypeP>& type_args_of(TypeP t) const {
        return t->kind == TK::Struct ? P.structs[static_cast<std::size_t>(t->decl)].type_args
                                     : P.enums[static_cast<std::size_t>(t->decl)].type_args;
    }
    std::map<std::string, int>& methods_of(TypeP t) {
        const int o = origin_of(t);
        const auto i = static_cast<std::size_t>(o >= 0 ? o : t->decl);
        return t->kind == TK::Struct ? P.structs[i].methods : P.enums[i].methods;
    }

    // ------------------------------------------------------------------ helpers
    void err(const Span& s, const std::string& m, const std::string& help = {}) {
        std::string where = inst_name_;
        if (where.size() > 60) where = where.substr(0, 57) + "...";
        D.error("type", s, where.empty() ? m : "in instantiation '" + where + "': " + m, help);
    }
    void warn(const Span& s, const std::string& m, const std::string& help = {}) { if (!quiet_) D.warning("lint", s, m, help); }

    int add_def(const std::string& name, SymKind kind, const std::string& detail, const Span& span,
                const std::string& doc = {}, int owner = -1) {
        if (quiet_ || span.file < 0) return -1; // built-in declarations have no source
        SymbolDef d; d.name = name; d.kind = kind; d.detail = detail; d.span = span; d.doc = doc; d.owner = owner;
        P.defs.push_back(std::move(d));
        return static_cast<int>(P.defs.size()) - 1;
    }
    void use(const Span& s, int def) { if (def >= 0 && !quiet_) P.uses.push_back({s, def}); }
    void member_site(const Span& s, TypeP t) { if (!quiet_) P.member_sites.push_back({s, t}); }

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
            for (auto& t : m->traits) {
                if (trait_index.count(t->name) || builtin_trait_bits(t->name) || is_primitive_name(t->name) || t->name == "Self") {
                    err(t->name_span, "trait '" + t->name + "' is already defined" +
                                          std::string(builtin_trait_bits(t->name) ? " (it is a built-in trait)" : "")); continue;
                }
                const int idx = static_cast<int>(traits_.size());
                t->index = idx;
                TraitData d; d.name = t->name; d.decl = t.get();
                std::string detail = "trait " + t->name;
                for (std::size_t k = 0; k < t->supers.size(); ++k) detail += (k ? " + " : ": ") + t->supers[k];
                d.def = add_def(t->name, SymKind::Trait, detail, t->name_span, t->doc);
                TParam self; self.name = "Self"; self.traits.push_back(idx);
                tparams_.push_back(self);
                d.self_param = T.param(static_cast<int>(tparams_.size()) - 1, "Self");
                traits_.push_back(std::move(d));
                trait_index[t->name] = idx;
                TraitInfo info; info.name = t->name; info.decl = t.get();
                P.traits.push_back(std::move(info));
            }
        }
        resolve_supertraits();
        for (auto& m : P.modules) {
            for (auto& s : m->structs) {
                if (struct_index.count(s->name) || enum_index.count(s->name) || trait_index.count(s->name) ||
                    is_primitive_name(s->name) || s->name == "Self") {
                    err(s->name_span, "type '" + s->name + "' is already defined"); continue;
                }
                const int idx = static_cast<int>(P.structs.size());
                s->index = idx;
                StructInfo info; info.name = s->name; info.base = s->name; info.decl = s.get();
                const auto params = declare_type_params(s->type_params);
                const std::string shown = s->name + param_list_text(params);
                if (!params.empty()) {
                    info.origin = idx; info.type_args = params; info.is_template = true; info.name = shown;
                    gtypes_[{false, idx}].params = params;
                }
                info.type = T.nominal(TK::Struct, idx, info.name, !params.empty());
                P.structs.push_back(std::move(info));
                struct_index[s->name] = idx;
                struct_def.push_back(add_def(s->name, SymKind::Struct, "struct " + s->name + bounds_text(s->type_params), s->name_span, s->doc));
            }
            for (auto& e : m->enums) {
                if (struct_index.count(e->name) || enum_index.count(e->name) || trait_index.count(e->name) ||
                    is_primitive_name(e->name) || e->name == "Self") {
                    err(e->name_span, "type '" + e->name + "' is already defined"); continue;
                }
                const int idx = static_cast<int>(P.enums.size());
                e->index = idx;
                EnumInfo info; info.name = e->name; info.base = e->name; info.decl = e.get();
                const auto params = declare_type_params(e->type_params);
                if (!params.empty()) {
                    info.origin = idx; info.type_args = params; info.is_template = true; info.name = e->name + param_list_text(params);
                    gtypes_[{true, idx}].params = params;
                }
                info.type = T.nominal(TK::Enum, idx, info.name, !params.empty());
                P.enums.push_back(std::move(info));
                enum_index[e->name] = idx;
                enum_def.push_back(add_def(e->name, SymKind::Enum, "enum " + e->name + bounds_text(e->type_params), e->name_span, e->doc));
            }
        }
    }

    // ---- type parameters and bounds
    // Resolves `trait A: B + Eq` into each trait's transitive supertraits, rejecting unknown
    // names, repeats and cycles. The trait's `Self` gets the supertraits as bounds, so provided
    // methods can call their methods and operators.
    void resolve_supertraits() {
        const std::size_t n = traits_.size();
        std::vector<std::vector<int>> direct(n);
        std::vector<unsigned> bits(n, 0);
        for (std::size_t i = 0; i < n; ++i) {
            const TraitDecl* t = traits_[i].decl;
            for (std::size_t k = 0; k < t->supers.size(); ++k) {
                const std::string& b = t->supers[k];
                const Span sp = t->super_spans[k];
                if (unsigned bb = builtin_trait_bits(b)) { bits[i] |= bb; continue; }
                auto it = trait_index.find(b);
                if (it == trait_index.end()) {
                    // Runs before structs and enums are collected, so look their names up directly.
                    bool is_type = is_primitive_name(b);
                    for (auto& m : P.modules) {
                        for (auto& st : m->structs) is_type = is_type || st->name == b;
                        for (auto& en : m->enums) is_type = is_type || en->name == b;
                    }
                    err(sp, "unknown trait '" + b + "'", is_type ? "'" + b + "' is a type; supertraits name traits such as Eq, Show, or a declared trait"
                                                                 : "built-in traits are Eq, Ord, Num, Key, and Show");
                    continue;
                }
                use(sp, traits_[static_cast<std::size_t>(it->second)].def);
                if (it->second == static_cast<int>(i)) { err(sp, "trait '" + b + "' cannot be its own supertrait"); continue; }
                if (std::find(direct[i].begin(), direct[i].end(), it->second) != direct[i].end()) {
                    err(sp, "supertrait '" + b + "' is listed twice"); continue;
                }
                direct[i].push_back(it->second);
            }
        }
        // Depth-first closure; a trait reached again while on the current path is a cycle.
        std::vector<int> state(n, 0); // 0 unvisited, 1 on the path, 2 done
        std::vector<int> path;
        std::function<void(int)> visit = [&](int i) {
            state[static_cast<std::size_t>(i)] = 1;
            path.push_back(i);
            TraitData& td = traits_[static_cast<std::size_t>(i)];
            td.super_builtin |= bits[static_cast<std::size_t>(i)];
            auto add = [&td, i](int x) { if (x != i && std::find(td.supers.begin(), td.supers.end(), x) == td.supers.end()) td.supers.push_back(x); };
            for (std::size_t k = 0; k < direct[static_cast<std::size_t>(i)].size(); ++k) {
                const int s2 = direct[static_cast<std::size_t>(i)][k];
                if (state[static_cast<std::size_t>(s2)] == 1) {
                    std::string chain;
                    auto from = std::find(path.begin(), path.end(), s2);
                    for (auto p = from; p != path.end(); ++p) chain += traits_[static_cast<std::size_t>(*p)].name + " -> ";
                    chain += traits_[static_cast<std::size_t>(s2)].name;
                    const TraitDecl* t = td.decl;
                    std::size_t at = 0;
                    for (std::size_t q = 0; q < t->supers.size(); ++q) if (t->supers[q] == traits_[static_cast<std::size_t>(s2)].name) { at = q; break; }
                    err(t->super_spans[at], "supertraits form a cycle: " + chain, "remove one of the supertraits in the cycle");
                    continue;
                }
                if (state[static_cast<std::size_t>(s2)] == 0) visit(s2);
                const TraitData& sd = traits_[static_cast<std::size_t>(s2)];
                add(s2);
                for (int x : sd.supers) add(x);
                td.super_builtin |= sd.super_builtin;
            }
            path.pop_back();
            state[static_cast<std::size_t>(i)] = 2;
        };
        for (std::size_t i = 0; i < n; ++i) if (state[i] == 0) visit(static_cast<int>(i));
        for (auto& td : traits_) {
            TParam& self = tparams_[static_cast<std::size_t>(td.self_param->decl)];
            self.builtin |= td.super_builtin;
            for (int x : td.supers) if (std::find(self.traits.begin(), self.traits.end(), x) == self.traits.end()) self.traits.push_back(x);
        }
    }
    // `impl A for X` needs X to implement every supertrait of A (checked once all impls are known).
    void check_supertrait_impls() {
        static const std::pair<unsigned, const char*> names[] = {{B_Num, "Num"}, {B_Ord, "Ord"}, {B_Key, "Key"}, {B_Eq, "Eq"}, {B_Show, "Show"}};
        for (std::size_t k = 0; k < impls_.size(); ++k) {
            const TraitImpl im = impls_[k];
            if (!im.decl) continue;
            const TraitData& td = traits_[static_cast<std::size_t>(im.trait)];
            for (const auto& [bit, name] : names) {
                if ((td.super_builtin & bit) && !has_builtin(im.target, bit)) {
                    err(im.decl->name_span, "'" + im.decl->type_name + "' implements '" + td.name + "' but not its supertrait '" + name + "'",
                        bound_help(name));
                    break;
                }
            }
            for (int sup : td.supers) {
                if (implements(im.target, sup)) continue;
                const std::string& sn = traits_[static_cast<std::size_t>(sup)].name;
                err(im.decl->name_span, "'" + im.decl->type_name + "' implements '" + td.name + "' but not its supertrait '" + sn + "'",
                    "add: impl " + sn + " for " + im.decl->type_name + " { ... }");
            }
        }
    }
    static unsigned builtin_trait_bits(const std::string& n) {
        if (n == "Eq") return B_Eq;
        if (n == "Ord") return B_Ord | B_Eq | B_Show;
        if (n == "Num") return B_Num | B_Ord | B_Eq | B_Show;
        if (n == "Key") return B_Key | B_Eq | B_Show;
        if (n == "Show") return B_Show;
        return 0;
    }
    static std::string bounds_text(const std::vector<GenericParam>& ps) {
        if (ps.empty()) return {};
        std::string s = "<";
        for (std::size_t i = 0; i < ps.size(); ++i) {
            s += (i ? ", " : "") + ps[i].name;
            for (std::size_t k = 0; k < ps[i].bounds.size(); ++k) s += (k ? " + " : ": ") + ps[i].bounds[k];
        }
        return s + ">";
    }
    static std::string param_list_text(const std::vector<TypeP>& ps) {
        if (ps.empty()) return {};
        std::string s = "<";
        for (std::size_t i = 0; i < ps.size(); ++i) s += (i ? ", " : "") + type_name(ps[i]);
        return s + ">";
    }
    void add_bounds(int id, const GenericParam& g) {
        for (std::size_t k = 0; k < g.bounds.size(); ++k) {
            const std::string& b = g.bounds[k];
            const Span sp = k < g.bound_spans.size() ? g.bound_spans[k] : g.span;
            if (unsigned bits = builtin_trait_bits(b)) { tparams_[static_cast<std::size_t>(id)].builtin |= bits; continue; }
            if (auto it = trait_index.find(b); it != trait_index.end()) {
                auto& ts = tparams_[static_cast<std::size_t>(id)].traits;
                if (std::find(ts.begin(), ts.end(), it->second) == ts.end()) ts.push_back(it->second);
                // A bound brings its supertraits along: `T: Shape` with `trait Shape: Describe + Eq`.
                const TraitData& td = traits_[static_cast<std::size_t>(it->second)];
                tparams_[static_cast<std::size_t>(id)].builtin |= td.super_builtin;
                for (int x : td.supers) if (std::find(ts.begin(), ts.end(), x) == ts.end()) ts.push_back(x);
                use(sp, td.def);
                continue;
            }
            const bool is_type = struct_index.count(b) || enum_index.count(b) || is_primitive_name(b);
            err(sp, "unknown trait '" + b + "'", is_type ? "'" + b + "' is a type; bounds name traits such as Eq, Ord, Num, Key, Show, or a declared trait"
                                                         : "built-in traits are Eq, Ord, Num, Key, and Show");
        }
    }
    TypeP new_param(const GenericParam& g) {
        const int id = static_cast<int>(tparams_.size());
        TParam tp; tp.name = g.name;
        tparams_.push_back(tp);
        add_bounds(id, g);
        std::string detail = "type parameter " + g.name;
        for (std::size_t k = 0; k < g.bounds.size(); ++k) detail += (k ? " + " : ": ") + g.bounds[k];
        tparams_[static_cast<std::size_t>(id)].def = add_def(g.name, SymKind::TypeParam, detail, g.span);
        return T.param(id, g.name);
    }
    std::vector<TypeP> declare_type_params(const std::vector<GenericParam>& gs, const Names* outer = nullptr) {
        std::vector<TypeP> out;
        std::set<std::string> seen;
        for (auto& g : gs) {
            if (!seen.insert(g.name).second || (outer && outer->count(g.name)))
                err(g.span, "type parameter '" + g.name + "' is already declared");
            else if ((struct_index.count(g.name) || enum_index.count(g.name)) && opt.builtin_files.count(g.span.file)) {
                // allowed: see CheckOptions::builtin_files
            } else if (struct_index.count(g.name) || enum_index.count(g.name) || is_primitive_name(g.name) || g.name == "Self")
                err(g.span, "type parameter '" + g.name + "' has the same name as a type");
            out.push_back(new_param(g));
        }
        return out;
    }
    Names names_of(const std::vector<TypeP>& ps) const {
        Names n;
        for (TypeP p : ps) n[p->name] = {p, tparams_[static_cast<std::size_t>(p->decl)].def};
        return n;
    }

    bool has_builtin(TypeP t, unsigned bit) const {
        if (is_error(t)) return true;
        if (t->kind == TK::Param) return (tparams_[static_cast<std::size_t>(t->decl)].builtin & bit) == bit;
        switch (bit) {
            case B_Eq: return comparable_eq(t);
            case B_Ord: return t->kind == TK::Int || t->kind == TK::Float || t->kind == TK::String;
            case B_Num: return is_numeric(t);
            case B_Key: return is_key_type(t);
            case B_Show: return printable(t);
            default: return false;
        }
    }
    bool implements(TypeP t, int trait) {
        if (is_error(t)) return true;
        // Int and Float satisfy the prelude operator traits with their built-in operators
        // (generic instances are checked with the concrete type, so `a + b` stays built-in).
        if (t->kind == TK::Int || t->kind == TK::Float) {
            const std::string& n = traits_[static_cast<std::size_t>(trait)].name;
            const TraitData& td = traits_[static_cast<std::size_t>(trait)];
            if (td.decl && opt.builtin_files.count(td.decl->name_span.file) &&
                (n == "Add" || n == "Sub" || n == "Mul" || n == "Div" || n == "Rem" || n == "Neg"))
                return true;
        }
        if (t->kind == TK::Param) {
            const auto& ts = tparams_[static_cast<std::size_t>(t->decl)].traits;
            return std::find(ts.begin(), ts.end(), trait) != ts.end();
        }
        for (std::size_t k = 0; k < impls_.size(); ++k) {
            const TraitImpl im = impls_[k];
            if (im.trait != trait) continue;
            if (im.origin < 0) { if (im.target == t) return true; continue; }
            if ((t->kind != TK::Struct && t->kind != TK::Enum) || (t->kind == TK::Enum) != im.origin_enum || origin_of(t) != im.origin) continue;
            const std::vector<TypeP> args = type_args_of(t);
            bool ok = true;
            for (std::size_t i = 0; i < im.params.size() && i < args.size() && ok; ++i) ok = satisfies(im.params[i], args[i], nullptr);
            if (ok) return true;
        }
        return false;
    }
    // Whether `t` satisfies every bound of type parameter `p`; `why` receives the first unmet bound.
    bool satisfies(TypeP p, TypeP t, std::string* why) {
        const TParam tp = tparams_[static_cast<std::size_t>(p->decl)];
        static const std::pair<unsigned, const char*> names[] = {{B_Num, "Num"}, {B_Ord, "Ord"}, {B_Key, "Key"}, {B_Eq, "Eq"}, {B_Show, "Show"}};
        for (const auto& [bit, name] : names) {
            if ((tp.builtin & bit) && !has_builtin(t, bit)) { if (why) *why = name; return false; }
        }
        for (int tr : tp.traits) {
            if (!implements(t, tr)) { if (why) *why = traits_[static_cast<std::size_t>(tr)].name; return false; }
        }
        return true;
    }
    void check_bound(TypeP p, TypeP arg, const Span& sp, const std::string& owner) {
        std::string why;
        if (!types_ready_) { pending_bounds_.push_back({p, arg, sp, owner}); return; }
        if (!satisfies(p, arg, &why))
            err(sp, type_name(arg) + " does not implement '" + why + "', required by type parameter '" + p->name + "' of " + owner,
                bound_help(why));
    }
    std::string bound_help(const std::string& why) const {
        if (why == "Eq") return "Eq holds for types without function values";
        if (why == "Ord") return "Ord holds for Int, Float, and String";
        if (why == "Num") return "Num holds for Int and Float";
        if (why == "Key") return "Key holds for Int, String, and Bool (the map key types)";
        if (why == "Show") return "Show holds for every type except functions";
        return "implement it with: impl " + why + " for ... { ... }";
    }

    // ---- instantiation and substitution
    int type_depth(TypeP t) const {
        if (!t) return 0;
        switch (t->kind) {
            case TK::Array: case TK::Optional: return 1 + type_depth(t->a);
            case TK::Map: return 1 + std::max(type_depth(t->a), type_depth(t->b));
            case TK::Fn: { int d = type_depth(t->a); for (TypeP p : t->params) d = std::max(d, type_depth(p)); return 1 + d; }
            case TK::Struct: case TK::Enum: {
                int d = 0;
                if (origin_of(t) >= 0) for (TypeP a : type_args_of(t)) d = std::max(d, type_depth(a));
                return 1 + d;
            }
            default: return 1;
        }
    }
    TypeP instantiate_type(bool is_enum, int origin, const std::vector<TypeP>& args, const Span& sp) {
        GenericType& g = gtypes_[{is_enum, origin}];
        const TypeP tmpl = is_enum ? P.enums[static_cast<std::size_t>(origin)].type : P.structs[static_cast<std::size_t>(origin)].type;
        if (args == g.params) return tmpl;
        std::string key;
        bool has_param = false;
        int depth = 0;
        for (TypeP a : args) {
            if (is_error(a)) return T.error_t();
            key += type_key(*a) + ";";
            has_param = has_param || contains_param(a);
            depth = std::max(depth, type_depth(a));
        }
        if (auto it = g.instances.find(key); it != g.instances.end())
            return is_enum ? P.enums[static_cast<std::size_t>(it->second)].type : P.structs[static_cast<std::size_t>(it->second)].type;
        if (depth > 32) {
            if (!depth_reported_) err(sp, "generic type nesting is too deep (more than 32 levels)",
                                      "a generic type probably refers to itself with a growing argument, such as Node<[T]>");
            depth_reported_ = true;
            return T.error_t();
        }
        const std::string base = is_enum ? P.enums[static_cast<std::size_t>(origin)].base : P.structs[static_cast<std::size_t>(origin)].base;
        std::string name = base + param_list_text(args);
        if (is_tuple_name(base)) {
            name = "(";
            for (std::size_t i = 0; i < args.size(); ++i) name += (i ? ", " : "") + type_name(args[i]);
            name += ")";
        }
        int idx;
        if (is_enum) {
            idx = static_cast<int>(P.enums.size());
            EnumInfo info; info.name = name; info.base = base; info.decl = P.enums[static_cast<std::size_t>(origin)].decl;
            info.origin = origin; info.type_args = args; info.is_template = has_param;
            info.type = T.nominal(TK::Enum, idx, name, has_param);
            P.enums.push_back(std::move(info));
        } else {
            idx = static_cast<int>(P.structs.size());
            StructInfo info; info.name = name; info.base = base; info.decl = P.structs[static_cast<std::size_t>(origin)].decl;
            info.origin = origin; info.type_args = args; info.is_template = has_param;
            info.type = T.nominal(TK::Struct, idx, name, has_param);
            P.structs.push_back(std::move(info));
        }
        g.instances[key] = idx;
        if (types_ready_) fill_instance(is_enum, idx); else pending_fill_.push_back({is_enum, idx});
        return is_enum ? P.enums[static_cast<std::size_t>(idx)].type : P.structs[static_cast<std::size_t>(idx)].type;
    }
    void fill_instance(bool is_enum, int idx) {
        const int origin = is_enum ? P.enums[static_cast<std::size_t>(idx)].origin : P.structs[static_cast<std::size_t>(idx)].origin;
        const std::vector<TypeP> params = gtypes_[{is_enum, origin}].params;
        const std::vector<TypeP> args = is_enum ? P.enums[static_cast<std::size_t>(idx)].type_args : P.structs[static_cast<std::size_t>(idx)].type_args;
        Subst s;
        for (std::size_t i = 0; i < params.size() && i < args.size(); ++i) s[params[i]->decl] = args[i];
        const Span sp = is_enum ? P.enums[static_cast<std::size_t>(idx)].decl->name_span : P.structs[static_cast<std::size_t>(idx)].decl->name_span;
        if (is_enum) {
            std::vector<VariantInfo> vs = P.enums[static_cast<std::size_t>(origin)].variants;
            for (auto& v : vs) for (auto& t : v.payload) t = subst(t, s, sp);
            P.enums[static_cast<std::size_t>(idx)].variants = std::move(vs);
        } else {
            std::vector<TypeP> fs = P.structs[static_cast<std::size_t>(origin)].field_types;
            for (auto& t : fs) t = subst(t, s, sp);
            P.structs[static_cast<std::size_t>(idx)].field_names = P.structs[static_cast<std::size_t>(origin)].field_names;
            P.structs[static_cast<std::size_t>(idx)].field_types = std::move(fs);
        }
    }
    TypeP subst(TypeP t, const Subst& s, const Span& sp) {
        if (!contains_param(t) || s.empty()) return t;
        switch (t->kind) {
            case TK::Param: { auto it = s.find(t->decl); return it == s.end() ? t : it->second; }
            case TK::Array: { TypeP e = subst(t->a, s, sp); return is_error(e) ? e : T.array(e); }
            case TK::Map: {
                TypeP k = subst(t->a, s, sp), v = subst(t->b, s, sp);
                return is_error(k) || is_error(v) ? T.error_t() : T.map(k, v);
            }
            case TK::Optional: return T.optional(subst(t->a, s, sp));
            case TK::Fn: {
                std::vector<TypeP> ps;
                for (TypeP p : t->params) ps.push_back(subst(p, s, sp));
                return T.fn(std::move(ps), subst(t->a, s, sp));
            }
            case TK::Struct: case TK::Enum: {
                const bool en = t->kind == TK::Enum;
                const int origin = origin_of(t);
                std::vector<TypeP> args = type_args_of(t);
                for (auto& a : args) a = subst(a, s, sp);
                return instantiate_type(en, origin, args, sp);
            }
            default: return t;
        }
    }
    // Binds free type parameters in `pat` by structural matching against `act`.
    void unify(TypeP pat, TypeP act, Subst& s, const std::set<int>& free) {
        if (!pat || !act || is_error(act) || !contains_param(pat)) return;
        switch (pat->kind) {
            case TK::Param:
                if (free.count(pat->decl) && !s.count(pat->decl) && act->kind != TK::Null && act->kind != TK::Void) s[pat->decl] = act;
                return;
            case TK::Array: if (act->kind == TK::Array) unify(pat->a, act->a, s, free); return;
            case TK::Map: if (act->kind == TK::Map) { unify(pat->a, act->a, s, free); unify(pat->b, act->b, s, free); } return;
            case TK::Optional: unify(pat->a, act->kind == TK::Optional ? act->a : act, s, free); return;
            case TK::Fn:
                if (act->kind == TK::Fn && act->params.size() == pat->params.size()) {
                    for (std::size_t i = 0; i < pat->params.size(); ++i) unify(pat->params[i], act->params[i], s, free);
                    unify(pat->a, act->a, s, free);
                }
                return;
            case TK::Struct: case TK::Enum:
                if (act->kind == pat->kind && origin_of(pat) >= 0 && origin_of(pat) == origin_of(act)) {
                    const std::vector<TypeP> pa = type_args_of(pat), aa = type_args_of(act);
                    for (std::size_t i = 0; i < pa.size() && i < aa.size(); ++i) unify(pa[i], aa[i], s, free);
                }
                return;
            default: return;
        }
    }
    bool mentions_unbound(TypeP t, const std::set<int>& free, const Subst& s) const {
        if (!contains_param(t)) return false;
        switch (t->kind) {
            case TK::Param: return free.count(t->decl) && !s.count(t->decl);
            case TK::Array: case TK::Optional: return mentions_unbound(t->a, free, s);
            case TK::Map: return mentions_unbound(t->a, free, s) || mentions_unbound(t->b, free, s);
            case TK::Fn:
                for (TypeP p : t->params) if (mentions_unbound(p, free, s)) return true;
                return mentions_unbound(t->a, free, s);
            case TK::Struct: case TK::Enum:
                for (TypeP a : type_args_of(t)) if (mentions_unbound(a, free, s)) return true;
                return false;
            default: return false;
        }
    }
    static bool is_primitive_name(const std::string& n) {
        return n == "Int" || n == "Float" || n == "Bool" || n == "String" || n == "Void";
    }

    TypeP resolve_type(const TypeExpr* t) {
        if (!t) return T.void_t();
        switch (t->kind) {
            case TypeExpr::Kind::Named: {
                for (auto it = env_.rbegin(); it != env_.rend(); ++it) {
                    auto f = it->find(t->name);
                    if (f == it->end()) continue;
                    if (!t->args.empty()) err(t->span, "'" + t->name + "' does not take type arguments");
                    use(t->span, f->second.second);
                    return f->second.first;
                }
                if (t->name == "Self") { err(t->span, "'Self' can only be used inside 'impl' and 'trait' blocks"); return T.error_t(); }
                if (is_primitive_name(t->name) && !t->args.empty()) err(t->span, "type '" + t->name + "' does not take type arguments");
                if (t->name == "Int") return T.int_t();
                if (t->name == "Float") return T.float_t();
                if (t->name == "Bool") return T.bool_t();
                if (t->name == "String") return T.string_t();
                if (t->name == "Void") return T.void_t();
                const bool is_struct = struct_index.count(t->name) > 0;
                if (is_struct || enum_index.count(t->name)) {
                    const int idx = is_struct ? struct_index[t->name] : enum_index[t->name];
                    use(t->span, is_struct ? struct_def_of(idx) : enum_def_of(idx));
                    const TypeP tmpl = is_struct ? P.structs[static_cast<std::size_t>(idx)].type : P.enums[static_cast<std::size_t>(idx)].type;
                    if (origin_of(tmpl) < 0) {
                        if (!t->args.empty()) { err(t->span, "type '" + t->name + "' is not generic"); return T.error_t(); }
                        return tmpl;
                    }
                    const std::vector<TypeP> params = gtypes_[{!is_struct, idx}].params;
                    if (t->args.size() != params.size()) {
                        err(t->span, "type '" + t->name + "' expects " + std::to_string(params.size()) + " type argument" +
                                         (params.size() == 1 ? "" : "s") + ", found " + std::to_string(t->args.size()),
                            "write the arguments in angle brackets, for example: " + t->name + param_list_text(params));
                        return T.error_t();
                    }
                    std::vector<TypeP> args;
                    for (std::size_t i = 0; i < t->args.size(); ++i) {
                        TypeP a = resolve_type(t->args[i].get());
                        if (a->kind == TK::Void) { err(t->args[i]->span, "Void cannot be a type argument"); a = T.error_t(); }
                        if (is_error(a)) return T.error_t();
                        check_bound(params[i], a, t->args[i]->span, "'" + t->name + "'");
                        args.push_back(a);
                    }
                    return instantiate_type(!is_struct, idx, args, t->span);
                }
                if (trait_index.count(t->name) || builtin_trait_bits(t->name)) {
                    err(t->span, "'" + t->name + "' is a trait, not a type",
                        "use a type parameter with a bound instead, for example: fn f<T: " + t->name + ">(x: T)");
                    return T.error_t();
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
                if (!is_error(k) && !has_builtin(k, B_Key)) {
                    err(t->args[0]->span, "map keys must be Int, String, or Bool, not " + type_name(k),
                        k->kind == TK::Param ? "add the bound " + k->name + ": Key" : ""); return T.error_t();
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
        const std::size_t declared_structs = P.structs.size(), declared_enums = P.enums.size();
        for (std::size_t si = 0; si < declared_structs; ++si) {
            auto& info = P.structs[si];
            env_.push_back(names_of(info.origin >= 0 ? gtypes_[{false, static_cast<int>(si)}].params : std::vector<TypeP>{}));
            field_def.emplace_back();
            std::set<std::string> seen;
            for (auto& f : info.decl->fields) {
                if (!seen.insert(f.name).second) err(f.span, "duplicate field '" + f.name + "'");
                TypeP ft = resolve_type(f.type.get());
                if (ft->kind == TK::Void) { err(f.span, "fields cannot have type Void"); ft = T.error_t(); }
                info.field_names.push_back(f.name);
                info.field_types.push_back(ft);
                field_def.back().push_back(add_def(f.name, SymKind::Field, f.name + ": " + type_name(ft), f.span, f.doc,
                                                   struct_def_of(static_cast<int>(si))));
            }
            env_.pop_back();
        }
        for (std::size_t ei = 0; ei < declared_enums; ++ei) {
            auto& info = P.enums[ei];
            env_.push_back(names_of(info.origin >= 0 ? gtypes_[{true, static_cast<int>(ei)}].params : std::vector<TypeP>{}));
            variant_def.emplace_back();
            std::set<std::string> seen;
            if (info.decl->variants.empty()) err(info.decl->name_span, "enum '" + info.name + "' must have at least one variant");
            for (auto& v : info.decl->variants) {
                if (!seen.insert(v.name).second) err(v.span, "duplicate variant '" + v.name + "'");
                VariantInfo vi; vi.name = v.name;
                std::string detail = info.base + "." + v.name;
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
                variant_def.back().push_back(add_def(v.name, SymKind::Variant, detail, v.span, v.doc, enum_def_of(static_cast<int>(ei))));
            }
            env_.pop_back();
        }
        // Instances named in field types could not be filled before every template was resolved.
        types_ready_ = true;
        for (std::size_t k = 0; k < pending_fill_.size(); ++k) fill_instance(pending_fill_[k].first, pending_fill_[k].second);
        pending_fill_.clear();
        const auto bounds = pending_bounds_;
        pending_bounds_.clear();
        for (auto& b : bounds) check_bound(b.param, b.arg, b.span, b.owner);
    }

    // Recursive structs and enums are allowed (the native backend boxes the recursive fields), but
    // a type must have a finite value: a struct whose fields always contain another value of the
    // same type, or an enum whose every variant does, could never be constructed.
    void check_uninhabited_types() {
        const std::size_t ns = P.structs.size();
        const std::size_t total = ns + P.enums.size();
        std::vector<char> ok(total, 0);
        auto finite = [&](TypeP t) {
            if (!t) return true;
            if (t->kind == TK::Struct) return ok[static_cast<std::size_t>(t->decl)] != 0;
            if (t->kind == TK::Enum) return ok[ns + static_cast<std::size_t>(t->decl)] != 0;
            return true; // optionals, arrays, maps and functions all have an empty value
        };
        for (bool changed = true; changed;) {
            changed = false;
            for (std::size_t i = 0; i < total; ++i) {
                if (ok[i]) continue;
                bool f;
                if (i < ns) {
                    f = true;
                    for (TypeP ft : P.structs[i].field_types) f = f && finite(ft);
                } else {
                    const auto& vs = P.enums[i - ns].variants;
                    f = vs.empty();
                    for (auto& v : vs) {
                        bool all = true;
                        for (TypeP pt : v.payload) all = all && finite(pt);
                        f = f || all;
                    }
                }
                if (f) { ok[i] = 1; changed = true; }
            }
        }
        for (std::size_t i = 0; i < total; ++i) {
            if (ok[i]) continue;
            const bool is_struct = i < ns;
            const int origin = is_struct ? P.structs[i].origin : P.enums[i - ns].origin;
            if (origin >= 0 && static_cast<std::size_t>(origin) != (is_struct ? i : i - ns)) continue; // report templates, not instances
            const Span sp = is_struct ? P.structs[i].decl->name_span : P.enums[i - ns].decl->name_span;
            const std::string name = is_struct ? P.structs[i].name : P.enums[i - ns].name;
            err(sp, "type '" + name + "' can never be constructed: every value of it contains another value of a recursive type",
                is_struct ? "make the recursive field optional, for example next: " + name + "?"
                          : "add a variant that does not contain '" + name + "', for example Leaf");
        }
    }

    std::string signature(const FnInfo& f) const {
        std::string s = "fn " + f.qualified + bounds_text(f.decl->type_params) + "(";
        bool first = true;
        if (f.has_self) { s += f.self_mut ? "var self" : "self"; first = false; }
        for (std::size_t i = 0; i < f.params.size(); ++i) {
            if (!first) s += ", ";
            first = false;
            s += (f.decl->params[i].is_var ? "var " : "") + f.decl->params[i].name + ": " + type_name(f.params[i]);
        }
        s += ")";
        if (f.ret->kind != TK::Void) s += " -> " + type_name(f.ret);
        return s;
    }

    // `owner_params` are the owning generic type's parameters (bound from the receiver's type
    // arguments); `owner_def` overrides the tooling owner (trait methods); `quiet` marks
    // synthesized declarations (provided trait methods) that must not produce tooling records.
    int register_fn(FnDecl* d, int owner, bool owner_is_enum, TypeP self_type, const std::string& owner_name,
                    const std::vector<TypeP>& owner_params = {}, int owner_def_override = -2, bool quiet = false) {
        if (quiet) ++quiet_;
        Names names = names_of(owner_params);
        if (self_type) names["Self"] = {self_type, -1};
        const std::vector<TypeP> own = declare_type_params(d->type_params, &names);
        for (TypeP p : own) names[p->name] = {p, tparams_[static_cast<std::size_t>(p->decl)].def};
        env_.push_back(names);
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
        env_.pop_back();
        const bool generic = !own.empty() || !owner_params.empty();
        info.is_template = generic;
        const int idx = static_cast<int>(P.fns.size());
        if (generic) {
            GenericFn g; g.owner_params = owner_params; g.own_params = own;
            P.generated_decls.push_back(clone_fn(*d));
            g.pristine = P.generated_decls.back().get();
            gfns_[idx] = std::move(g);
        }
        d->index = idx;
        P.fns.push_back(std::move(info));
        fn_env_[idx] = names;
        const int owner_def = owner_def_override != -2 ? owner_def_override
                              : owner < 0 ? -1
                              : owner_is_enum ? enum_def_of(owner)
                                              : struct_def_of(owner);
        fn_def.push_back(add_def(d->name, self_type ? SymKind::Method : SymKind::Function,
                                 signature(P.fns.back()), d->name_span, d->doc, owner_def));
        if (quiet) { quiet_fns_.insert(idx); --quiet_; }
        return idx;
    }

    // ---- traits
    void collect_trait_methods() {
        for (auto& td : traits_) {
            TraitDecl* decl = td.decl;
            std::set<std::string> seen;
            for (auto& f : decl->methods) {
                if (!seen.insert(f->name).second) { err(f->name_span, "method '" + f->name + "' is already declared in this trait"); continue; }
                if (!f->type_params.empty()) {
                    err(f->type_params.front().span, "generic trait methods are not supported yet",
                        "declare the type parameter on the trait's users instead");
                    f->type_params.clear();
                }
                TraitMethod m;
                m.name = f->name; m.has_self = f->has_self; m.self_mut = f->self_mutable; m.decl = f.get();
                if (f->has_body) {
                    const int idx = register_fn(f.get(), -1, false, td.self_param, td.name, {td.self_param}, td.def);
                    m.params = P.fns[static_cast<std::size_t>(idx)].params;
                    m.ret = P.fns[static_cast<std::size_t>(idx)].ret;
                    m.def = fn_def[static_cast<std::size_t>(idx)];
                    m.provided = idx;
                } else {
                    env_.push_back(Names{{"Self", {td.self_param, -1}}});
                    for (auto& p : f->params) {
                        TypeP pt = p.type ? resolve_type(p.type.get()) : T.error_t();
                        if (pt->kind == TK::Void) { err(p.span, "parameters cannot have type Void"); pt = T.error_t(); }
                        m.params.push_back(pt);
                    }
                    m.ret = f->ret ? resolve_type(f->ret.get()) : T.void_t();
                    env_.pop_back();
                    FnInfo shown; shown.qualified = td.name + "." + f->name; shown.decl = f.get(); shown.params = m.params; shown.ret = m.ret;
                    shown.has_self = m.has_self; shown.self_mut = m.self_mut;
                    m.def = add_def(f->name, SymKind::Method, signature(shown), f->name_span, f->doc, td.def);
                }
                td.methods.push_back(std::move(m));
                P.traits[static_cast<std::size_t>(decl->index)].methods.push_back(f->name);
            }
        }
        // A method named like one of a supertrait's would make `x.name()` on a bounded value ambiguous.
        for (auto& td : traits_) {
            for (auto& m : td.methods) {
                for (int sup : td.supers) {
                    const TraitData& sd = traits_[static_cast<std::size_t>(sup)];
                    if (std::any_of(sd.methods.begin(), sd.methods.end(), [&m](const TraitMethod& o) { return o.name == m.name; }))
                        err(m.decl->name_span, "method '" + m.name + "' is already declared by supertrait '" + sd.name + "'",
                            "rename it, or rely on the supertrait's method");
                }
            }
        }
    }

    std::string trait_sig_text(const TraitMethod& m, TypeP self) {
        Subst s;
        (void)self;
        std::string out = "fn " + m.name + "(";
        bool first = true;
        if (m.has_self) { out += m.self_mut ? "var self" : "self"; first = false; }
        for (std::size_t i = 0; i < m.params.size(); ++i) {
            if (!first) out += ", ";
            first = false;
            out += (m.decl->params[i].is_var ? "var " : "") + m.decl->params[i].name + ": " + type_name(m.params[i]);
        }
        out += ")";
        if (m.ret && m.ret->kind != TK::Void) out += " -> " + type_name(m.ret);
        return out;
    }

    // Validates `impl Trait for Type` and adds provided methods the impl does not override.
    void check_trait_impl(ImplDecl& impl, int tid, const std::map<std::string, int>& written, std::map<std::string, int>* methods,
                          int owner, bool is_enum, TypeP self_type, const std::vector<TypeP>& owner_params) {
        const TraitData td = traits_[static_cast<std::size_t>(tid)];
        Subst self_s{{td.self_param->decl, self_type}};
        for (const auto& entry : written) {
            const std::string& name = entry.first;
            const int idx = entry.second;
            const auto it = std::find_if(td.methods.begin(), td.methods.end(), [&name](const TraitMethod& m) { return m.name == name; });
            const FnInfo f = P.fns[static_cast<std::size_t>(idx)];
            if (it == td.methods.end()) {
                err(f.decl->name_span, "method '" + name + "' is not a member of trait '" + td.name + "'",
                    "move it to a separate block: impl " + impl.type_name + " { ... }");
                continue;
            }
            bool same = f.has_self == it->has_self && f.self_mut == it->self_mut && f.params.size() == it->params.size() &&
                        f.decl->type_params.empty() && f.ret == subst(it->ret, self_s, f.decl->name_span);
            for (std::size_t i = 0; same && i < f.params.size(); ++i)
                same = f.params[i] == subst(it->params[i], self_s, f.decl->name_span) && f.decl->params[i].is_var == it->decl->params[i].is_var;
            if (!same)
                err(f.decl->name_span, "method '" + name + "' does not match its declaration in trait '" + td.name + "'",
                    "expected: " + trait_sig_text(*it, self_type) + " (with Self = " + type_name(self_type) + ")");
        }
        for (auto& m : td.methods) {
            if (written.count(m.name)) continue;
            if (m.provided < 0) {
                err(impl.name_span, "'" + impl.type_name + "' does not implement '" + m.name + "', required by trait '" + td.name + "'",
                    "add: " + trait_sig_text(m, self_type) + " { ... }");
                continue;
            }
            if (methods->count(m.name)) {
                err(impl.name_span, "provided method '" + td.name + "." + m.name + "' conflicts with an existing method of '" + impl.type_name + "'");
                continue;
            }
            P.generated_decls.push_back(clone_fn(*gfns_[m.provided].pristine));
            FnDecl* d = P.generated_decls.back().get();
            (*methods)[m.name] = register_fn(d, owner, is_enum, self_type, impl.type_name, owner_params, -2, true);
        }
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
                int tid = -1;
                if (!impl->trait_name.empty()) {
                    if (auto it = trait_index.find(impl->trait_name); it != trait_index.end()) {
                        tid = it->second;
                        use(impl->trait_span, traits_[static_cast<std::size_t>(tid)].def);
                    } else if (builtin_trait_bits(impl->trait_name)) {
                        err(impl->trait_span, "'" + impl->trait_name + "' is a built-in trait and cannot be implemented by hand",
                            bound_help(impl->trait_name)); continue;
                    } else {
                        err(impl->trait_span, "unknown trait '" + impl->trait_name + "'"); continue;
                    }
                }
                if (auto it = struct_index.find(impl->type_name); it != struct_index.end()) {
                    owner = it->second; methods = &P.structs[static_cast<std::size_t>(owner)].methods;
                    self_type = P.structs[static_cast<std::size_t>(owner)].type;
                    field_names = &P.structs[static_cast<std::size_t>(owner)].field_names;
                    use(impl->name_span, struct_def_of(owner));
                } else if (auto it2 = enum_index.find(impl->type_name); it2 != enum_index.end()) {
                    owner = it2->second; is_enum = true; methods = &P.enums[static_cast<std::size_t>(owner)].methods;
                    self_type = P.enums[static_cast<std::size_t>(owner)].type;
                    use(impl->name_span, enum_def_of(owner));
                } else if (impl->type_name == "Int" || impl->type_name == "Float" || impl->type_name == "Bool" || impl->type_name == "String") {
                    if (tid < 0) {
                        err(impl->name_span, "methods can only be added to built-in type '" + impl->type_name + "' through a trait",
                            "declare a trait and write: impl MyTrait for " + impl->type_name + " { ... }");
                        continue;
                    }
                    methods = &P.primitive_methods[impl->type_name];
                    self_type = impl->type_name == "Int" ? T.int_t() : impl->type_name == "Float" ? T.float_t()
                              : impl->type_name == "Bool" ? T.bool_t() : T.string_t();
                } else {
                    err(impl->name_span, "cannot add methods to unknown type '" + impl->type_name + "'",
                        "methods can be added to structs and enums declared in this program");
                    continue;
                }
                // Generic types: methods see the type's parameters. A `where` clause gives this
                // impl its own copies of the parameters with extra bounds (conditional methods).
                std::vector<TypeP> owner_params;
                const int origin = origin_of(self_type);
                if (origin >= 0) {
                    owner_params = gtypes_[{is_enum, origin}].params;
                    if (!impl->where_clauses.empty()) {
                        std::vector<TypeP> fresh;
                        for (TypeP p : owner_params) {
                            TParam tp = tparams_[static_cast<std::size_t>(p->decl)];
                            tparams_.push_back(tp);
                            fresh.push_back(T.param(static_cast<int>(tparams_.size()) - 1, p->name));
                        }
                        for (auto& w : impl->where_clauses) {
                            auto f = std::find_if(fresh.begin(), fresh.end(), [&](TypeP p) { return p->name == w.name; });
                            if (f == fresh.end()) { err(w.span, "'" + w.name + "' is not a type parameter of '" + impl->type_name + "'"); continue; }
                            use(w.span, tparams_[static_cast<std::size_t>((*f)->decl)].def);
                            add_bounds((*f)->decl, w);
                        }
                        owner_params = fresh;
                        self_type = instantiate_type(is_enum, origin, fresh, impl->name_span);
                    }
                } else if (!impl->where_clauses.empty()) {
                    err(impl->where_clauses.front().span, "'where' clauses are only allowed on impls of generic types");
                }
                if (tid >= 0) {
                    for (auto& other : impls_) {
                        if (other.trait != tid) continue;
                        if ((origin >= 0 && other.origin == origin && other.origin_enum == is_enum) || (origin < 0 && other.target == self_type))
                            err(impl->name_span, "trait '" + impl->trait_name + "' is already implemented for '" + impl->type_name + "'");
                    }
                }
                std::map<std::string, int> written;
                for (auto& f : impl->methods) {
                    if (methods->count(f->name)) { err(f->name_span, "method '" + f->name + "' is already defined"); continue; }
                    if (field_names && std::find(field_names->begin(), field_names->end(), f->name) != field_names->end())
                        err(f->name_span, "method '" + f->name + "' has the same name as a field");
                    if (owner < 0) {
                        for (auto& bm : members_of(P, self_type))
                            if (bm.name == f->name) err(f->name_span, "'" + f->name + "' is already a built-in method of " + impl->type_name);
                    }
                    const int idx = register_fn(f.get(), owner, is_enum, self_type, impl->type_name, owner_params);
                    (*methods)[f->name] = idx;
                    written[f->name] = idx;
                }
                if (tid >= 0) {
                    check_trait_impl(*impl, tid, written, methods, owner, is_enum, self_type, owner_params);
                    TraitImpl rec; rec.trait = tid; rec.target = self_type; rec.origin = origin; rec.origin_enum = is_enum; rec.params = owner_params; rec.decl = impl.get();
                    impls_.push_back(rec);
                }
            }
        }
        check_supertrait_impls();
        for (auto& [name, idx] : fn_index) {
            if (name == "main") {
                const auto& f = P.fns[static_cast<std::size_t>(idx)];
                if (f.is_template) err(f.decl->name_span, "'main' cannot be generic");
                else if (!f.params.empty() || f.ret->kind != TK::Void)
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
                if (e.op == "~") { r.i = ~r.i; return r; }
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
                if (op == "&") out = l.i & r.i;
                else if (op == "|") out = l.i | r.i;
                else if (op == "^") out = l.i ^ r.i;
                else if (op == "<<" || op == ">>") {
                    if (r.i < 0 || r.i > 63) return fail("shift amount " + std::to_string(r.i) + " is out of range 0..63");
                    out = op == "<<" ? kr::shl_bits(l.i, r.i) : kr::shr_bits(l.i, r.i);
                }
                else if (op == "+") overflow = kr::add_overflow(l.i, r.i, &out);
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
        if (s.def >= 0) P.defs[static_cast<std::size_t>(s.def)].scope_end = end;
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
        const bool tmpl = f.is_template;
        const bool instance = f.instance_of >= 0;
        const bool quiet = instance || quiet_fns_.count(idx) > 0;
        const auto env_it = fn_env_.find(idx);
        if (env_it != fn_env_.end()) env_.push_back(env_it->second);
        if (quiet) ++quiet_;
        if (tmpl) ++abstract_;
        const int saved_depth = depth_;
        const std::string saved_inst = inst_name_;
        if (instance) { depth_ = inst_depth_[idx]; inst_name_ = f.qualified; }
        const std::size_t errors_before = D.error_count();
        check_body(idx);
        if (tmpl) { auto& g = gfns_[idx]; g.checked = true; g.body_ok = D.error_count() == errors_before; }
        depth_ = saved_depth;
        inst_name_ = saved_inst;
        if (tmpl) --abstract_;
        if (quiet) --quiet_;
        if (env_it != fn_env_.end()) env_.pop_back();
    }

    // Instances are checked after every ordinary body, since checking may request more instances.
    void check_instances() {
        for (std::size_t k = 0; k < worklist_.size(); ++k) {
            const int idx = worklist_[k];
            const int tmpl = P.fns[static_cast<std::size_t>(idx)].instance_of;
            if (!gfns_[tmpl].body_ok) continue; // the template's own errors were already reported
            check_function(idx);
        }
    }

    void check_body(int idx) {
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
            const int s = declare(p.name, f.params[i], p.is_var, p.span, true);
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
                if (s.shape && !check_shape(*s.shape, t)) t = T.error_t(); // no follow-on errors from the element lets
                const int id = declare(s.name, t, s.mutable_binding, s.name_span);
                s.slot = syms[static_cast<std::size_t>(id)].slot;
                if (s.shape) syms[static_cast<std::size_t>(id)].used = true;
                return;
            }
            case Stmt::Kind::Expr: {
                if (s.expr->kind == Expr::Kind::Match) s.expr->value_unused = true;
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
                if (s.shape) {
                    TypeP t = expr(*s.expr, nullptr);
                    s.slot = ctx->next_slot++; // holds the tested value
                    push_scope(s.body.close);
                    pattern(*s.shape, t);
                    block_body(s.body);
                    pop_scope();
                    if (s.else_if) stmt(*s.else_if);
                    if (s.else_block) scoped_block(*s.else_block);
                    return;
                }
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
            case Stmt::Kind::WhileLet: {
                if (s.shape) {
                    TypeP t = expr(*s.expr, nullptr);
                    s.slot = ctx->next_slot++;
                    ++ctx->loop_depth;
                    push_scope(s.body.close);
                    pattern(*s.shape, t);
                    block_body(s.body);
                    pop_scope();
                    --ctx->loop_depth;
                    return;
                }
                TypeP t = expr(*s.expr, nullptr);
                TypeP inner = T.error_t();
                if (!is_error(t)) {
                    if (t->kind != TK::Optional) err(s.expr->span, "'while let' requires an optional value, found " + type_name(t),
                                                     "use a plain 'while' loop with a Bool condition");
                    else inner = t->a;
                }
                s.type = inner;
                ++ctx->loop_depth;
                push_scope(s.body.close);
                const int id = declare(s.name, inner, false, s.name_span);
                s.slot = syms[static_cast<std::size_t>(id)].slot;
                block_body(s.body);
                pop_scope();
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
        std::string help = "Kuro has no implicit truthiness";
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
        if (s.shape && !check_shape(*s.shape, elem)) elem = T.error_t();
        const int id = declare(s.name, elem, false, s.name_span);
        s.slot = syms[static_cast<std::size_t>(id)].slot;
        if (s.shape) syms[static_cast<std::size_t>(id)].used = true;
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
        const std::string op = s.assign_op.substr(0, s.assign_op.size() - 1);
        if (operator_trait(op, false) && overloadable(want)) {
            if (!simple_place(*s.target)) {
                err(s.span, "compound assignment '" + s.assign_op + "' on " + type_name(want) + " needs a variable or field target",
                    "write it out: target = target " + op + " value");
                expr(*s.expr, nullptr);
                return;
            }
            auto bin = std::make_unique<Expr>();
            bin->kind = Expr::Kind::Binary; bin->span = s.span; bin->op = op;
            bin->left = clone_expr(*s.target); bin->right = std::move(s.expr);
            s.expr = std::move(bin);
            s.assign_op = "=";
            TypeP got = expr(*s.expr, want);
            require(*s.expr, got, want, "compound assignment '" + op + "='");
            return;
        }
        TypeP got = expr(*s.expr, want);
        TypeP result = arith_result(op, want, got, s.span);
        if (!is_error(result) && !is_error(want) && result != want)
            err(s.span, "compound assignment '" + s.assign_op + "' produces " + type_name(result) + " but the target is " + type_name(want));
        // reserve scratch slots for evaluating index keys once
        s.temp_slot = ctx->next_slot;
        ctx->next_slot += 8;
    }

    static bool simple_place(const Expr& x) {
        if (x.kind == Expr::Kind::Ident) return true;
        return x.kind == Expr::Kind::Field && simple_place(*x.left);
    }
    static bool is_bitwise(const std::string& op) {
        return op == "&" || op == "|" || op == "^" || op == "<<" || op == ">>";
    }
    TypeP arith_result(const std::string& op, TypeP l, TypeP r, const Span& sp) {
        if (is_error(l) || is_error(r)) return T.error_t();
        if (is_bitwise(op)) {
            if (l->kind == TK::Int && r->kind == TK::Int) return l;
            err(sp, "operator '" + op + "' requires Int operands, found " + type_name(l) + " and " + type_name(r),
                l->kind == TK::Bool && r->kind == TK::Bool ? "use 'and', 'or' or '!=' for Bool values"
                : (l->kind == TK::Float || r->kind == TK::Float) ? "bitwise operators work on Int; convert with int(...)" : "");
            return T.error_t();
        }
        if (op == "+" && l->kind == TK::String && r->kind == TK::String) return T.string_t();
        if (l == r && (l->kind == TK::Int || l->kind == TK::Float)) return l;
        if (l == r && l->kind == TK::Param && has_builtin(l, B_Num)) return l;
        std::string help;
        if (l == r && l->kind == TK::Param) help = "add a bound: " + l->name + ": Num";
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
        if (e.by_ref && !ref_ok_.count(&e)) {
            err(e.ref_span, "'&' marks an argument for a 'var' parameter, and this parameter is not 'var'",
                "remove the '&'; the value is passed as a copy");
            ref_ok_.insert(&e); // report once
        }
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
            case Expr::Kind::Ident: return ident(e, expected);
            case Expr::Kind::Unary: {
                TypeP t = expr(*e.right, e.op == "!" ? T.bool_t() : expected);
                if (is_error(t)) return set(e, t);
                if (e.op == "!") {
                    if (t->kind != TK::Bool) { err(e.span, "operator '!' requires Bool, found " + type_name(t)); return set(e, T.error_t()); }
                    return set(e, t);
                }
                if (e.op == "~") {
                    if (t->kind != TK::Int) { err(e.span, "operator '~' requires Int, found " + type_name(t)); return set(e, T.error_t()); }
                    return set(e, t);
                }
                if (overloadable(t)) return overloaded_operator(e, t, "Neg", true);
                if (!numeric_like(t)) { err(e.span, "operator '-' requires Int or Float, found " + type_name(t)); return set(e, T.error_t()); }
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
            case Expr::Kind::Call: return checked_type_args(e, *e.left, [&] { return call(e, expected); });
            case Expr::Kind::MethodCall: return checked_type_args(e, e, [&] { return method_call(e, expected); });
            case Expr::Kind::Field: return field(e, expected);
            case Expr::Kind::Index: return index(e);
            case Expr::Kind::Array: return array_lit(e, expected);
            case Expr::Kind::Map: return map_lit(e, expected);
            case Expr::Kind::StructLit: return struct_lit(e, expected);
            case Expr::Kind::Lambda: return lambda(e, expected);
            case Expr::Kind::Match: return match_expr(e, expected);
            case Expr::Kind::Try: return try_expr(e, expected);
            case Expr::Kind::EnumCase: break;
            case Expr::Kind::If: return if_expr(e, expected);
        }
        return set(e, T.error_t());
    }

    // `Result` is any enum named Result whose variants are Ok(T) and Err(E) - the prelude's, or
    // a program's own declaration of the same shape (which replaces the prelude's).
    const EnumInfo* result_info(TypeP t) const {
        if (!t || t->kind != TK::Enum) return nullptr;
        const EnumInfo& info = P.enums[static_cast<std::size_t>(t->decl)];
        const std::string& name = info.base.empty() ? info.name : info.base;
        if (name != "Result" || info.variants.size() != 2) return nullptr;
        if (info.variants[0].name != "Ok" || info.variants[0].payload.size() != 1) return nullptr;
        if (info.variants[1].name != "Err" || info.variants[1].payload.size() != 1) return nullptr;
        return &info;
    }

    // Postfix `?`. On a Result it yields the Ok value or returns the Err from the enclosing
    // function, whose return type must be a Result with the same error type. On an optional it
    // yields the value or returns null from a function that returns an optional.
    TypeP try_expr(Expr& e, TypeP expected) {
        TypeP ret = ctx->ret;
        const bool known_ret = !ctx->infer_ret;
        TypeP t = expr(*e.left, ret && ret->kind == TK::Optional && expected ? T.optional(expected) : nullptr);
        if (is_error(t)) return set(e, t);
        const std::string where = ctx->lambda ? "closure" : "function";
        if (ctx->const_ctx) { err(e.span, "'?' cannot be used in a constant expression"); return set(e, T.error_t()); }
        if (!known_ret) {
            err(e.span, "'?' needs the closure's return type to be declared", "annotate the closure: fn(...) -> Result<T, E> { ... }");
            return set(e, T.error_t());
        }
        if (t->kind == TK::Optional) {
            if (!ret || ret->kind != TK::Optional) {
                err(e.span, "'?' on an optional value requires the enclosing " + where + " to return an optional",
                    ret && ret->kind != TK::Void ? "this " + where + " returns " + type_name(ret) + "; use '?" "?' to supply a default instead"
                                                 : "use 'if let' or '?" "?' to handle the missing value here");
                return set(e, T.error_t());
            }
            e.variant = -1;
            return set(e, t->a);
        }
        const EnumInfo* info = result_info(t);
        if (!info) {
            err(e.left->span, "'?' requires a Result or an optional value, found " + type_name(t));
            return set(e, T.error_t());
        }
        const EnumInfo* ret_info = result_info(ret);
        if (!ret_info) {
            const bool top = !ctx->decl && !ctx->lambda;
            err(e.span, top ? "'?' cannot be used at the top level of a script"
                            : "'?' on a Result requires the enclosing " + where + " to return a Result",
                top ? "move the code into a function that returns Result<T, E>, or handle the error with 'match'"
                    : "this " + where + " returns " + type_name(ret ? ret : T.void_t()) + "; handle the error with 'match' or 'unwrap_or'");
            return set(e, T.error_t());
        }
        TypeP err_t = info->variants[1].payload[0];
        TypeP ret_err = ret_info->variants[1].payload[0];
        if (err_t != ret_err) {
            err(e.span, "'?' cannot propagate an error of type " + type_name(err_t) + " from a " + where + " whose error type is " + type_name(ret_err),
                "convert the error first, for example: .map_err(fn(e: " + type_name(err_t) + ") -> " + type_name(ret_err) + " { ... })?");
            return set(e, T.error_t());
        }
        e.type_id = ret->decl;
        e.variant = 1;
        return set(e, info->variants[0].payload[0]);
    }

    bool numeric_like(TypeP t) const { return is_numeric(t) || (t && t->kind == TK::Param && has_builtin(t, B_Num)); }
    bool printable(TypeP t) const {
        if (!t) return false;
        switch (t->kind) {
            case TK::Param: return (tparams_[static_cast<std::size_t>(t->decl)].builtin & B_Show) != 0;
            case TK::Void: case TK::Fn: return false;
            case TK::Array: case TK::Optional: return printable(t->a);
            case TK::Map: return printable(t->a) && printable(t->b);
            default: return true;
        }
    }
    bool comparable_eq(TypeP t) const { std::set<TypeP> seen; return comparable_eq(t, seen); }
    // `seen` breaks cycles through recursive structs and enums (a cycle adds no new requirement).
    bool comparable_eq(TypeP t, std::set<TypeP>& seen) const {
        if (!t) return false;
        switch (t->kind) {
            case TK::Fn: case TK::Void: return false;
            case TK::Param: return (tparams_[static_cast<std::size_t>(t->decl)].builtin & B_Eq) != 0;
            case TK::Array: case TK::Optional: return comparable_eq(t->a, seen);
            case TK::Map: return comparable_eq(t->b, seen);
            case TK::Struct:
                if (!seen.insert(t).second) return true;
                for (TypeP f : P.structs[static_cast<std::size_t>(t->decl)].field_types) if (!comparable_eq(f, seen)) return false;
                return true;
            case TK::Enum:
                if (!seen.insert(t).second) return true;
                for (auto& v : P.enums[static_cast<std::size_t>(t->decl)].variants)
                    for (TypeP f : v.payload) if (!comparable_eq(f, seen)) return false;
                return true;
            default: return true;
        }
    }

    // A generic function used as a value: `identity<Int>`, or `identity` where a function type
    // is expected (`let f: fn(Int) -> Int = identity`, an argument of type fn(T) -> U). The
    // type parameters come from the explicit arguments or the expected type, and the value is
    // the matching instance.
    TypeP generic_fn_value(Expr& e, int tmpl, TypeP expected) {
        const FnInfo f = P.fns[static_cast<std::size_t>(tmpl)];
        const GenericFn g = gfns_[tmpl];
        use(e.span, fn_def[static_cast<std::size_t>(tmpl)]);
        const std::string what = "'" + e.text + "'";
        if (has_var_params(f.decl)) {
            err(e.span, "function " + what + " has 'var' parameters and cannot be used as a value",
                "call it directly, or wrap it in a closure that returns the new value");
            return T.error_t();
        }
        Subst s;
        if (!e.type_args.empty()) {
            if (e.type_args.size() != g.own_params.size()) {
                const std::size_t want = g.own_params.size();
                err(e.type_args.front()->span, what + " takes " + std::to_string(want) + " type argument" + (want == 1 ? "" : "s") + ", but " +
                                                   std::to_string(e.type_args.size()) + (e.type_args.size() == 1 ? " was" : " were") + " given");
                for (auto& t : e.type_args) resolve_type(t.get());
                return T.error_t();
            }
            for (std::size_t i = 0; i < e.type_args.size(); ++i) {
                TypeP a = resolve_type(e.type_args[i].get());
                if (is_error(a)) return T.error_t();
                s[g.own_params[i]->decl] = a;
            }
        } else if (expected && expected->kind == TK::Fn && expected->params.size() == f.params.size()) {
            std::set<int> free;
            for (TypeP p : g.own_params) free.insert(p->decl);
            for (std::size_t i = 0; i < f.params.size(); ++i) unify(f.params[i], expected->params[i], s, free);
            unify(f.ret, expected->a, s, free);
        }
        for (TypeP p : g.own_params) {
            if (s.count(p->decl)) continue;
            err(e.span, "cannot infer type parameter '" + p->name + "' of " + what + " used as a value",
                "give the type arguments, for example: " + e.text + "<Int>, or annotate the expected function type");
            return T.error_t();
        }
        for (TypeP p : g.own_params) {
            std::string why;
            TypeP a = s[p->decl];
            if (is_error(a) || satisfies(p, a, &why)) continue;
            err(e.span, what + " requires " + p->name + ": " + why + ", but " + type_name(a) + " does not implement '" + why + "'", bound_help(why));
            return T.error_t();
        }
        e.ref = RefKind::Function; e.ref_id = tmpl;
        bool concrete = true;
        for (TypeP p : g.own_params) if (contains_param(s[p->decl])) concrete = false;
        if (concrete) {
            const int inst = instantiate_fn(tmpl, s, e.span);
            if (inst < 0) return T.error_t();
            e.ref_id = inst;
        }
        std::vector<TypeP> ps;
        for (TypeP pt : f.params) ps.push_back(subst(pt, s, e.span));
        return T.fn(ps, subst(f.ret, s, e.span));
    }

    TypeP ident(Expr& e, TypeP expected = nullptr) {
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
            if (f.is_template) return set(e, generic_fn_value(e, it->second, expected));
            if (!e.type_args.empty()) {
                err(e.type_args.front()->span, "type arguments can only be given to a generic function, and '" + e.text + "' is not one",
                    "remove the '<...>'");
                for (auto& t : e.type_args) resolve_type(t.get());
            }
            e.ref = RefKind::Function; e.ref_id = it->second;
            use(e.span, fn_def[static_cast<std::size_t>(it->second)]);
            if (has_var_params(f.decl)) {
                err(e.span, "function '" + e.text + "' has 'var' parameters and cannot be used as a value",
                    "call it directly, or wrap it in a closure that returns the new value");
                return set(e, T.error_t());
            }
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

    // ---- operator overloading: `a + b` on a struct, enum or type parameter calls the
    // prelude trait method (`Add.add`), so `impl Add for Vec2` gives Vec2 a `+`.
    static const char* operator_trait(const std::string& op, bool unary) {
        if (unary) return op == "-" ? "Neg" : nullptr;
        if (op == "+") return "Add";
        if (op == "-") return "Sub";
        if (op == "*") return "Mul";
        if (op == "/") return "Div";
        if (op == "%") return "Rem";
        return nullptr;
    }
    static std::string trait_method_name(const std::string& trait) {
        std::string m = trait;
        m[0] = static_cast<char>(m[0] - 'A' + 'a');
        return m;
    }
    bool overloadable(TypeP t) const {
        if (!t) return false;
        if (t->kind == TK::Struct) return !is_tuple(t);
        if (t->kind == TK::Enum) return true;
        return t->kind == TK::Param && !has_builtin(t, B_Num);
    }
    // Rewrites `e` (Binary with `left`/`right`, or Unary with `right`) into a method call on
    // the already-checked operand `lhs` of type `l`.
    TypeP overloaded_operator(Expr& e, TypeP l, const std::string& trait, bool unary) {
        const auto ti = trait_index.find(trait);
        const std::string m = trait_method_name(trait);
        const std::string shown = unary ? "-" : e.op;
        if (ti == trait_index.end() || !implements(l, ti->second)) {
            if (l->kind == TK::Param)
                err(e.span, "operator '" + shown + "' is not defined for type parameter '" + l->name + "'",
                    "add a bound: " + l->name + ": Num for numbers, or " + l->name + ": " + trait + " for any type that implements it");
            else
                err(e.span, "operator '" + shown + "' is not defined for " + type_name(l),
                    "implement the " + trait + " trait: impl " + trait + " for " + type_name(l) + " { fn " + m + "(self" +
                        (unary ? "" : ", other: " + type_name(l)) + ") -> " + type_name(l) + " { ... } }");
            if (!unary) expr(*e.right, nullptr);
            return set(e, T.error_t());
        }
        if (unary) e.left = std::move(e.right);
        else e.args.push_back(std::move(e.right));
        e.right.reset();
        e.kind = Expr::Kind::MethodCall;
        e.text = m;
        prechecked_ = {e.left.get(), l};
        return method_call(e, nullptr);
    }
    std::pair<const Expr*, TypeP> prechecked_{nullptr, nullptr};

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
        if (const char* trait = operator_trait(op, false); trait && overloadable(l)) return overloaded_operator(e, l, trait, false);
        TypeP r = expr(*e.right, l);
        if (op == "<" || op == "<=" || op == ">" || op == ">=") {
            if (is_error(l) || is_error(r)) return set(e, T.bool_t());
            if (l != r || !(l->kind == TK::Int || l->kind == TK::Float || l->kind == TK::String || (l->kind == TK::Param && has_builtin(l, B_Ord))))
                err(e.span, "operator '" + op + "' cannot compare " + type_name(l) + " and " + type_name(r),
                    l != r && is_numeric(l) && is_numeric(r) ? "convert one side with float(...) or int(...)"
                    : l == r && l->kind == TK::Param ? "add a bound: " + l->name + ": Ord"
                                                     : "ordering is defined for Int, Float, String, and type parameters bounded by Ord");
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
    void check_args(Expr& e, const std::vector<TypeP>& params, const std::string& what, std::size_t offset = 0,
                    const FnDecl* decl = nullptr) {
        arity(e, e.args.size(), params.size(), what);
        allow_refs(e, decl);
        for (std::size_t i = 0; i < e.args.size(); ++i) {
            TypeP want = i < params.size() ? params[i] : nullptr;
            TypeP got = expr(*e.args[i], want);
            if (want) require(*e.args[i], got, want, "argument " + std::to_string(i + 1 + offset) + " of " + what);
        }
        check_refs(e, decl, params);
    }

    // ---- `var` parameters (see docs/memory-model.md)
    static bool has_var_params(const FnDecl* d) {
        if (!d) return false;
        for (auto& p : d->params) if (p.is_var) return true;
        return false;
    }
    void allow_refs(Expr& e, const FnDecl* d) {
        if (!d) return;
        for (std::size_t i = 0; i < e.args.size() && i < d->params.size(); ++i)
            if (d->params[i].is_var) ref_ok_.insert(e.args[i].get());
    }
    // A storage location as a root symbol plus steps. A step is a struct field, or an array
    // element whose index may be known at compile time (an Int literal or Int constant).
    struct Step { int field = -1; bool known = false; std::int64_t index = 0; };
    struct Access { int root = -1; std::vector<Step> steps; const Expr* e = nullptr; };
    bool place_index(const Expr& x, std::int64_t& out) const {
        switch (x.kind) {
            case Expr::Kind::Int: out = x.int_value; return true;
            case Expr::Kind::Ident: {
                if (x.ref != RefKind::Const || x.ref_id < 0 || static_cast<std::size_t>(x.ref_id) >= P.consts.size()) return false;
                const ConstInfo& c = P.consts[static_cast<std::size_t>(x.ref_id)];
                if (!c.type || is_error(c.type) || c.type->kind != TK::Int || c.value.kind != TK::Int) return false;
                out = c.value.i;
                return true;
            }
            default: return false;
        }
    }
    bool access_of(const Expr& x, Access& a) const {
        switch (x.kind) {
            case Expr::Kind::Ident: if (x.ref != RefKind::Local) return false; a.root = x.temp_slot; return true;
            case Expr::Kind::Field: {
                if (!access_of(*x.left, a)) return false;
                Step st; st.field = x.field_index; a.steps.push_back(st);
                return true;
            }
            case Expr::Kind::Index: {
                if (!access_of(*x.left, a)) return false;
                Step st;
                st.known = x.right && place_index(*x.right, st.index);
                a.steps.push_back(st);
                return true;
            }
            default: return false;
        }
    }
    // Two accesses overlap unless they part at different fields of the same struct or at
    // elements of the same array whose indices are distinct compile-time constants
    // (`swap(&xs[0], &xs[1])`). Any element with a run-time index may alias any other element.
    static bool overlaps(const Access& a, const Access& b) {
        if (a.root != b.root) return false;
        for (std::size_t i = 0; i < a.steps.size() && i < b.steps.size(); ++i) {
            const Step& x = a.steps[i];
            const Step& y = b.steps[i];
            const bool xe = x.field < 0, ye = y.field < 0;
            if (xe || ye) {
                if (xe && ye && x.known && y.known && x.index != y.index) return false;
                if (xe && ye && x.known && y.known) continue;
                return true;
            }
            if (x.field != y.field) return false;
        }
        return true;
    }
    // Checks the `&place` arguments of a call: they must match `var` parameters, be mutable
    // places of exactly the parameter type, and not overlap each other or a `var self` receiver
    // (the law of exclusivity).
    void check_refs(Expr& e, const FnDecl* d, const std::vector<TypeP>& params) {
        std::vector<Access> acc;
        if (e.kind == Expr::Kind::MethodCall && e.place_mutating && e.left) {
            Access a; a.e = e.left.get();
            if (access_of(*e.left, a)) acc.push_back(std::move(a));
        }
        bool any = false;
        for (std::size_t i = 0; i < e.args.size(); ++i) {
            Expr& x = *e.args[i];
            const bool is_var = d && i < d->params.size() && d->params[i].is_var;
            if (!is_var) continue;
            any = true;
            const std::string pname = d->params[i].name;
            if (!x.by_ref) {
                err(x.span, "parameter '" + pname + "' is 'var', so the argument must be a place written with '&'",
                    "write &" + std::string(x.kind == Expr::Kind::Ident ? x.text : "variable") + " to let the call modify it");
                continue;
            }
            if (is_error(x.type)) continue;
            if (!check_place(x, false)) continue;
            if (i < params.size() && params[i] && !is_error(params[i]) && x.type != params[i]) {
                err(x.span, "'var' parameter '" + pname + "' has type " + type_name(params[i]) + ", but this place has type " +
                                type_name(x.type),
                    "a 'var' argument must have exactly the parameter's type, because the call writes the value back");
                continue;
            }
            Access a; a.e = &x;
            if (access_of(x, a)) acc.push_back(std::move(a));
        }
        for (std::size_t i = 0; i < acc.size(); ++i)
            for (std::size_t j = 0; j < i; ++j)
                if (overlaps(acc[i], acc[j])) {
                    err(acc[i].e->span, "overlapping mutable accesses in one call",
                        "each '&' argument (and a 'var self' receiver) needs exclusive access; pass distinct variables, fields or constant indices, or copy one first");
                    break;
                }
        (void)any;
    }

    // Explicit type arguments (`f<Int>(x)`, `x.m<T>(y)`) are only meaningful for generic
    // functions and methods; generic_call consumes them. Anywhere else they are an error.
    bool type_args_used_ = false;
    template <class F> TypeP checked_type_args(Expr& e, Expr& holder, F&& check) {
        const bool saved = type_args_used_;
        type_args_used_ = false;
        const TypeP r = check();
        const bool used = type_args_used_;
        type_args_used_ = saved;
        if (!holder.type_args.empty() && !used) {
            std::string name = holder.text.empty() ? std::string("this call") : "'" + holder.text + "'";
            err(holder.type_args.front()->span, "type arguments can only be given to a generic function or method, and " + name + " is not one",
                "remove the '<...>' and let the types be inferred");
            for (auto& t : holder.type_args) resolve_type(t.get());
        }
        (void)e;
        return r;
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
                    if (gfns_.count(it->second)) {
                        const TypeP r = generic_call(e, it->second, {}, expected, "'" + f.name + "'", &callee.type_args);
                        callee.ref_id = e.ref_id;
                        return set(e, r);
                    }
                    e.ref = RefKind::Function; e.ref_id = it->second;
                    check_args(e, f.params, "'" + f.name + "'", 0, f.decl);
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
                // Bare `Ok(x)` / `Err(e)` construct the prelude's Result; the type arguments are
                // inferred from the expected type, as with `Result.Ok(x)`.
                if ((callee.text == "Ok" || callee.text == "Err") && enum_index.count("Result")) {
                    e.kind = Expr::Kind::MethodCall;
                    e.text = callee.text;
                    callee.text = "Result";
                    return method_call(e, expected);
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

    // ---- generic calls (see docs/generics.md)
    struct InferItem { Expr* e; TypeP pattern; std::string label; };
    // `Name.Variant` where Name is a generic enum and Variant has no payload: its type arguments
    // can only come from context.
    bool generic_unit_variant(const Expr& x) {
        if (x.kind != Expr::Kind::Field || !x.left || x.left->kind != Expr::Kind::Ident) return false;
        if (ctx && lookup_in(ctx, x.left->text) >= 0) return false; // a local value, not a type
        for (const auto& en : P.enums) {
            if (!en.is_template || (en.base.empty() ? en.name : en.base) != x.left->text) continue;
            for (const auto& v : en.variants) if (v.name == x.text && v.payload.empty()) return true;
        }
        return false;
    }
    // Binds the type parameters in `all` that `s` leaves open from the arguments (non-closures
    // first, then the expected result type, then closures, whose parameter types may need the
    // earlier bindings), checks the bounds and every argument, and returns the result type.
    TypeP infer(std::vector<InferItem>& items, TypeP ret, TypeP expected, const std::vector<TypeP>& all, Subst& s,
                const Span& sp, const std::string& what, bool& ok) {
        std::set<int> free;
        for (TypeP p : all) if (!s.count(p->decl)) free.insert(p->decl);
        std::vector<TypeP> got(items.size(), nullptr);
        // Closures, null, and empty literals take their type from context, so they wait.
        // So do bare unit variants of generic enums (`Tree.Leaf`), which need an expected type.
        auto deferred = [this](const Expr& x) {
            return x.kind == Expr::Kind::Lambda || x.kind == Expr::Kind::Null ||
                   ((x.kind == Expr::Kind::Array || x.kind == Expr::Kind::Map) && x.args.empty()) ||
                   generic_unit_variant(x);
        };
        // The expected result type binds first: in `return Tree.Branch(Tree.Leaf, x, Tree.Leaf)`
        // the function's return type says what T is before any argument is checked.
        if (expected && !is_error(expected) && ret && expected->kind != TK::Void) {
            TypeP exp = expected;
            if (exp->kind == TK::Optional && ret->kind != TK::Optional) exp = exp->a;
            unify(ret, exp, s, free);
        }
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (deferred(*items[i].e)) continue;
            TypeP want = mentions_unbound(items[i].pattern, free, s) ? nullptr : subst(items[i].pattern, s, sp);
            got[i] = expr(*items[i].e, want);
            unify(items[i].pattern, got[i], s, free);
        }
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (!deferred(*items[i].e)) continue;
            Subst partial = s;
            for (int f : free) if (!partial.count(f)) partial[f] = T.error_t();
            got[i] = expr(*items[i].e, subst(items[i].pattern, partial, sp));
            unify(items[i].pattern, got[i], s, free);
        }
        for (TypeP p : all) {
            if (s.count(p->decl)) continue;
            err(sp, "cannot infer type parameter '" + p->name + "' of " + what,
                "pass arguments that mention " + p->name + ", or give the result an annotated type");
            s[p->decl] = T.error_t();
            ok = false;
        }
        for (TypeP p : all) {
            TypeP a = s[p->decl];
            std::string why;
            if (is_error(a) || satisfies(p, a, &why)) continue;
            err(sp, what + " requires " + p->name + ": " + why + ", but " + type_name(a) + " does not implement '" + why + "'",
                bound_help(why));
            ok = false;
        }
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (!got[i]) continue;
            TypeP want = subst(items[i].pattern, s, sp);
            require(*items[i].e, got[i], want, items[i].label);
        }
        return ok ? subst(ret, s, sp) : T.error_t();
    }

    // Calls generic function `tmpl`; `preset` binds the owner type's parameters from the receiver.
    TypeP generic_call(Expr& e, int tmpl, Subst preset, TypeP expected, const std::string& what,
                       const std::vector<TypeExprP>* targs = nullptr) {
        const FnInfo f = P.fns[static_cast<std::size_t>(tmpl)];
        const GenericFn g = gfns_[tmpl];
        e.ref = RefKind::Function; e.ref_id = tmpl;
        if (targs && !targs->empty()) {
            // Explicit type arguments bind the function's own type parameters, in order; the
            // owner type's parameters still come from the receiver.
            type_args_used_ = true;
            if (targs->size() != g.own_params.size()) {
                const std::size_t want = g.own_params.size();
                err(targs->front()->span, what + " takes " + std::to_string(want) + " type argument" + (want == 1 ? "" : "s") + ", but " +
                                              std::to_string(targs->size()) + (targs->size() == 1 ? " was" : " were") + " given",
                    want == 0 ? "remove the '<...>'; the type parameters come from the receiver" : "");
                for (auto& t : *targs) resolve_type(t.get());
                for (auto& a : e.args) expr(*a, nullptr);
                return T.error_t();
            }
            for (std::size_t i = 0; i < targs->size(); ++i) preset[g.own_params[i]->decl] = resolve_type((*targs)[i].get());
        }
        if (e.args.size() != f.params.size()) {
            arity(e, e.args.size(), f.params.size(), what);
            for (auto& a : e.args) expr(*a, nullptr);
            return T.error_t();
        }
        std::vector<InferItem> items;
        for (std::size_t i = 0; i < e.args.size(); ++i) items.push_back({e.args[i].get(), f.params[i], "argument " + std::to_string(i + 1) + " of " + what});
        std::vector<TypeP> all = g.owner_params;
        all.insert(all.end(), g.own_params.begin(), g.own_params.end());
        bool ok = true;
        allow_refs(e, f.decl);
        const TypeP ret = infer(items, f.ret, expected, all, preset, e.span, what, ok);
        if (!ok) return T.error_t();
        {
            std::vector<TypeP> ps;
            for (TypeP pt : f.params) ps.push_back(subst(pt, preset, e.span));
            check_refs(e, f.decl, ps);
        }
        bool concrete = true;
        for (TypeP p : all) if (contains_param(preset[p->decl])) concrete = false;
        if (concrete) {
            const int inst = instantiate_fn(tmpl, preset, e.span);
            if (inst < 0) return T.error_t();
            e.ref_id = inst;
        }
        return ret;
    }

    int instantiate_fn(int tmpl, const Subst& s, const Span& sp) {
        std::vector<TypeP> owner_args, own_args;
        std::string key;
        {
            const GenericFn& g = gfns_[tmpl];
            for (TypeP p : g.owner_params) owner_args.push_back(s.at(p->decl));
            for (TypeP p : g.own_params) own_args.push_back(s.at(p->decl));
            for (TypeP a : owner_args) key += type_key(*a) + ";";
            key += "|";
            for (TypeP a : own_args) key += type_key(*a) + ";";
            if (auto it = g.instances.find(key); it != g.instances.end()) return it->second;
        }
        const int depth = depth_ + 1;
        if (depth > 64) {
            if (!depth_reported_)
                err(sp, "generic instantiation is too deep (more than 64 nested instances)",
                    "a generic function probably calls itself with a growing type argument, such as f([x]) inside f");
            depth_reported_ = true;
            return -1;
        }
        FnInfo info = P.fns[static_cast<std::size_t>(tmpl)];
        for (auto& p : info.params) p = subst(p, s, sp);
        info.ret = subst(info.ret, s, sp);
        if (info.self_type) info.self_type = subst(info.self_type, s, sp);
        info.is_template = false; info.instance_of = tmpl;
        info.type_args = owner_args;
        info.type_args.insert(info.type_args.end(), own_args.begin(), own_args.end());
        if (info.self_type && (info.self_type->kind == TK::Struct || info.self_type->kind == TK::Enum) && info.owner >= 0)
            info.owner = info.self_type->decl;
        info.qualified = (info.self_type ? type_name(info.self_type) + "." : std::string{}) + info.name + param_list_text(own_args);
        P.generated_decls.push_back(clone_fn(*gfns_[tmpl].pristine));
        FnDecl* d = P.generated_decls.back().get();
        const int idx = static_cast<int>(P.fns.size());
        d->index = idx;
        info.decl = d;
        P.fns.push_back(std::move(info));
        fn_def.push_back(fn_def[static_cast<std::size_t>(tmpl)]);
        Names env = fn_env_[tmpl];
        for (auto& [n, v] : env) { (void)n; v.first = subst(v.first, s, sp); }
        fn_env_[idx] = std::move(env);
        inst_depth_[idx] = depth;
        worklist_.push_back(idx);
        gfns_[tmpl].instances[key] = idx;
        return idx;
    }

    // `Tree<Int>` in `Tree<Int>.Leaf` or `Box<Int>.new(1)`: the receiver is the given instance of a
    // generic struct or enum, so nothing is left to infer (bare = false).
    TypeP explicit_type_ref(Expr& e) {
        const bool known = struct_index.count(e.text) || enum_index.count(e.text);
        bool generic = false;
        if (auto it = struct_index.find(e.text); it != struct_index.end()) generic = origin_of(P.structs[static_cast<std::size_t>(it->second)].type) >= 0;
        if (auto it = enum_index.find(e.text); it != enum_index.end()) generic = origin_of(P.enums[static_cast<std::size_t>(it->second)].type) >= 0;
        if (!known || !generic) {
            err(e.type_args.front()->span, known ? "type '" + e.text + "' is not generic and takes no type arguments"
                                                 : "type arguments before '.' need a generic struct or enum, and '" + e.text + "' is not one");
            for (auto& t : e.type_args) resolve_type(t.get());
            return T.error_t();
        }
        TypeExpr named;
        named.kind = TypeExpr::Kind::Named; named.name = e.text; named.span = e.span;
        for (auto& t : e.type_args) named.args.push_back(clone_type(*t));
        TypeP ty = resolve_type(&named);
        if (is_error(ty)) return ty;
        e.ref = RefKind::Type; e.type_id = ty->decl;
        use(e.span, ty->kind == TK::Enum ? enum_def_of(ty->decl) : struct_def_of(ty->decl));
        return ty;
    }

    // A type used as an expression receiver: `Self`/type parameters (bare = false, the
    // arguments are fixed) or a declared type, primitive, struct, or enum (bare = true).
    TypeP type_ref(Expr& e, bool& bare) {
        bare = false;
        if (e.kind != Expr::Kind::Ident) return nullptr;
        if (ctx && !ctx->const_ctx && lookup_in(ctx, e.text) >= 0) return nullptr;
        if (!e.type_args.empty()) return explicit_type_ref(e);
        for (auto it = env_.rbegin(); it != env_.rend(); ++it) {
            if (auto f = it->find(e.text); f != it->end()) {
                use(e.span, f->second.second);
                e.ref = RefKind::Type;
                e.type_id = (f->second.first->kind == TK::Struct || f->second.first->kind == TK::Enum) ? f->second.first->decl : -1;
                return f->second.first;
            }
        }
        bare = true;
        if (auto it = struct_index.find(e.text); it != struct_index.end()) {
            e.ref = RefKind::Type; e.type_id = it->second;
            use(e.span, struct_def_of(it->second));
            return P.structs[static_cast<std::size_t>(it->second)].type;
        }
        if (auto it = enum_index.find(e.text); it != enum_index.end()) {
            e.ref = RefKind::Type; e.type_id = it->second;
            use(e.span, enum_def_of(it->second));
            return P.enums[static_cast<std::size_t>(it->second)].type;
        }
        TypeP prim = e.text == "Int" ? T.int_t() : e.text == "Float" ? T.float_t() : e.text == "Bool" ? T.bool_t()
                   : e.text == "String" ? T.string_t() : nullptr;
        if (prim) { e.ref = RefKind::Type; e.type_id = -1; }
        return prim;
    }

    // Methods declared by the traits that bound type parameter `p`.
    const TraitMethod* trait_method(TypeP p, const std::string& name, std::string* trait_name) {
        for (int tr : tparams_[static_cast<std::size_t>(p->decl)].traits) {
            for (auto& m : traits_[static_cast<std::size_t>(tr)].methods)
                if (m.name == name) { if (trait_name) *trait_name = traits_[static_cast<std::size_t>(tr)].name; return &m; }
        }
        return nullptr;
    }
    std::string traits_declaring(const std::string& name) const {
        std::string out;
        for (auto& t : traits_)
            for (auto& m : t.methods) if (m.name == name) out += (out.empty() ? "" : ", ") + t.name;
        return out;
    }
    TypeP param_method(Expr& e, TypeP p, bool is_static) {
        std::string tname;
        const TraitMethod* m = trait_method(p, e.text, &tname);
        if (!m) {
            const std::string decl = traits_declaring(e.text);
            err(e.span, "type parameter '" + p->name + "' has no " + (is_static ? "static " : "") + "method named '" + e.text + "'",
                decl.empty() ? "methods on type parameters come from their trait bounds" : "add a bound: " + p->name + ": " + decl);
            for (auto& a : e.args) expr(*a, nullptr);
            return T.error_t();
        }
        const TraitMethod copy = *m;
        use(e.span, copy.def);
        Subst self{{traits_[static_cast<std::size_t>(trait_index[tname])].self_param->decl, p}};
        std::vector<TypeP> params;
        for (TypeP t : copy.params) params.push_back(subst(t, self, e.span));
        if (copy.has_self == is_static) {
            err(e.span, is_static ? "'" + tname + "." + e.text + "' is an instance method; call it on a value"
                                  : "'" + tname + "." + e.text + "' is a static method; call it on the type",
                is_static ? "example: value." + e.text + "(...)" : "example: " + p->name + "." + e.text + "(...)");
        }
        if (!is_static && copy.self_mut) {
            e.place_mutating = true;
            check_mutating_receiver(e);
            e.temp_slot = ctx->next_slot; ctx->next_slot += 8 + static_cast<int>(params.size());
        }
        check_args(e, params, "'" + tname + "." + e.text + "'", 0, copy.decl);
        return subst(copy.ret, self, e.span);
    }
    Subst owner_preset(int fn, TypeP receiver) {
        Subst s;
        const auto g = gfns_.find(fn);
        if (g == gfns_.end() || g->second.owner_params.empty() || !receiver || origin_of(receiver) < 0) return s;
        const std::vector<TypeP> args = type_args_of(receiver);
        for (std::size_t i = 0; i < g->second.owner_params.size() && i < args.size(); ++i) s[g->second.owner_params[i]->decl] = args[i];
        return s;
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
                if (ts.size() == 1 && !is_error(ts[0]) && !numeric_like(ts[0])) {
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
                if (ts.size() == 1 && !is_error(ts[0]) && !numeric_like(ts[0])) { err(e.args[0]->span, "abs() expects Int or Float"); return T.error_t(); }
                return ts.empty() ? T.error_t() : ts[0];
            }
            case Builtin::Min: case Builtin::Max: {
                auto ts = args_any();
                arity(e, ts.size(), 2, name);
                if (ts.size() == 2 && !is_error(ts[0]) && !is_error(ts[1])) {
                    if (ts[0] != ts[1] || !numeric_like(ts[0])) {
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

    TypeP method_call(Expr& e, TypeP expected) {
        bool bare = false;
        TypeP rt = nullptr;
        if (prechecked_.first == e.left.get()) {
            rt = prechecked_.second; // an overloaded operator's operand, checked already
            prechecked_ = {nullptr, nullptr};
        } else {
            if (TypeP ty = type_ref(*e.left, bare)) return set(e, static_call(e, ty, bare, expected));
            rt = expr(*e.left, nullptr);
        }
        member_site(e.span, rt);
        if (is_error(rt)) { for (auto& a : e.args) expr(*a, nullptr); return set(e, rt); }

        if (rt->kind == TK::Param) return set(e, param_method(e, rt, false));
        std::map<std::string, int>* own = nullptr;
        if (rt->kind == TK::Struct || rt->kind == TK::Enum) own = &methods_of(rt);
        else if (auto pm = P.primitive_methods.find(type_name(rt)); pm != P.primitive_methods.end()) own = &pm->second;
        if (own) {
            const auto it = own->find(e.text);
            if (it != own->end()) {
                const int idx = it->second;
                const FnInfo f = P.fns[static_cast<std::size_t>(idx)];
                use(e.span, fn_def[static_cast<std::size_t>(idx)]);
                if (!f.has_self) {
                    err(e.span, "'" + f.qualified + "' is a static method; call it on the type", "example: " + type_name(rt) + "." + e.text + "(...)");
                }
                e.ref = RefKind::Function; e.ref_id = idx;
                if (f.self_mut) {
                    e.place_mutating = true;
                    check_mutating_receiver(e);
                    e.temp_slot = ctx->next_slot; ctx->next_slot += 8 + static_cast<int>(f.params.size());
                }
                if (gfns_.count(idx)) return set(e, generic_call(e, idx, owner_preset(idx, rt), expected, "'" + f.qualified + "'", &e.type_args));
                check_args(e, f.params, "'" + f.qualified + "'", 0, f.decl);
                return set(e, f.ret);
            }
        }
        if (rt->kind == TK::Struct || rt->kind == TK::Enum) {
            if (rt->kind == TK::Struct) {
                auto& st = P.structs[static_cast<std::size_t>(rt->decl)];
                for (std::size_t i = 0; i < st.field_names.size(); ++i) {
                    if (st.field_names[i] == e.text && st.field_types[i]->kind == TK::Fn) {
                        // calling a function stored in a field: rewrite as Call(Field)
                        auto fld = std::make_unique<Expr>();
                        fld->kind = Expr::Kind::Field; fld->span = e.span; fld->text = e.text;
                        fld->left = std::move(e.left); fld->field_index = static_cast<int>(i); fld->type = st.field_types[i];
                        use(e.span, field_def_of(rt->decl, i));
                        e.kind = Expr::Kind::Call; e.left = std::move(fld);
                        check_args(e, st.field_types[i]->params, "field '" + e.left->text + "'");
                        return set(e, st.field_types[i]->a);
                    }
                }
            }
            std::string help = free_function_hint(e);
            if (help.empty()) help = member_hint(rt, e.text);
            err(e.span, "type " + type_name(rt) + " has no method named '" + e.text + "'", help);
            for (auto& a : e.args) expr(*a, nullptr);
            return set(e, T.error_t());
        }
        return set(e, builtin_method(e, rt, expected));
    }

    TypeP static_call(Expr& e, TypeP ty, bool bare, TypeP expected) {
        if (is_error(ty)) { for (auto& a : e.args) expr(*a, nullptr); return T.error_t(); }
        if (ty->kind == TK::Param) return param_method(e, ty, true);
        const std::string tname = type_name(ty);
        if (ty->kind == TK::Enum) {
            const int origin = origin_of(ty);
            const auto variants = P.enums[static_cast<std::size_t>(ty->decl)].variants;
            const std::string base = P.enums[static_cast<std::size_t>(ty->decl)].base;
            for (std::size_t v = 0; v < variants.size(); ++v) {
                if (variants[v].name != e.text) continue;
                e.kind = Expr::Kind::EnumCase; e.type_id = ty->decl; e.variant = static_cast<int>(v);
                use(e.span, variant_def_of(ty->decl, v));
                const std::string what = "variant '" + base + "." + e.text + "'";
                if (variants[v].payload.empty()) {
                    err(e.span, what + " has no payload", "write it without parentheses: " + base + "." + e.text);
                    for (auto& a : e.args) expr(*a, nullptr);
                    return ty;
                }
                if (bare && origin >= 0) {
                    if (e.args.size() != variants[v].payload.size()) {
                        arity(e, e.args.size(), variants[v].payload.size(), what);
                        for (auto& a : e.args) expr(*a, nullptr);
                        return T.error_t();
                    }
                    std::vector<InferItem> items;
                    for (std::size_t i = 0; i < e.args.size(); ++i)
                        items.push_back({e.args[i].get(), variants[v].payload[i], "argument " + std::to_string(i + 1) + " of " + what});
                    Subst sb; bool ok = true;
                    TypeP r = infer(items, ty, expected, gtypes_[{true, origin}].params, sb, e.span, what, ok);
                    if (!is_error(r)) e.type_id = r->decl;
                    return r;
                }
                check_args(e, variants[v].payload, what);
                return ty;
            }
        }
        std::map<std::string, int>* methods = nullptr;
        if (ty->kind == TK::Struct || ty->kind == TK::Enum) methods = &methods_of(ty);
        else if (auto pm = P.primitive_methods.find(tname); pm != P.primitive_methods.end()) methods = &pm->second;
        const auto it = methods ? methods->find(e.text) : std::map<std::string, int>::iterator{};
        if (!methods || it == methods->end()) {
            err(e.span, "type '" + (bare && origin_of(ty) >= 0 ? (ty->kind == TK::Enum ? P.enums[static_cast<std::size_t>(ty->decl)].base : P.structs[static_cast<std::size_t>(ty->decl)].base) : tname) +
                            "' has no " + (ty->kind == TK::Enum ? "variant or " : "") + "static method named '" + e.text + "'");
            for (auto& a : e.args) expr(*a, nullptr);
            return T.error_t();
        }
        const int idx = it->second;
        const FnInfo f = P.fns[static_cast<std::size_t>(idx)];
        use(e.span, fn_def[static_cast<std::size_t>(idx)]);
        if (f.has_self) {
            err(e.span, "'" + f.qualified + "' is an instance method; call it on a value", "example: value." + e.text + "(...)");
            for (auto& a : e.args) expr(*a, nullptr);
            return T.error_t();
        }
        if (gfns_.count(idx)) return generic_call(e, idx, bare ? Subst{} : owner_preset(idx, ty), expected, "'" + f.qualified + "'", &e.type_args);
        e.ref = RefKind::Function; e.ref_id = idx;
        check_args(e, f.params, "'" + f.qualified + "'", 0, f.decl);
        return f.ret;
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
                    if (E->kind != TK::Int && E->kind != TK::Float && E->kind != TK::String && !(E->kind == TK::Param && has_builtin(E, B_Ord)))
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

    // `xs.unique()` when `unique` is a free function (the prelude helpers are): say how to call it.
    std::string free_function_hint(const Expr& e) const {
        const std::string& name = e.text;
        const std::string receiver = e.left && e.left->kind == Expr::Kind::Ident ? e.left->text : "value";
        const auto it = fn_index.find(name);
        if (it == fn_index.end()) return {};
        const FnInfo& f = P.fns[static_cast<std::size_t>(it->second)];
        if (f.params.empty()) return {};
        return "'" + name + "' is a function, not a method: call it as " + name + "(" + receiver + (f.params.size() > 1 ? ", ...)" : ")");
    }

    void unknown_method(Expr& e, TypeP rt) {
        std::string help = free_function_hint(e);
        if (help.empty()) help = member_hint(rt, e.text);
        if (rt->kind == TK::Optional) help = "the value may be null; unwrap it first with 'if let' or '?" "?'";
        err(e.span, type_name(rt) + " has no method named '" + e.text + "'", help);
        for (auto& a : e.args) expr(*a, nullptr);
    }

    TypeP field(Expr& e, TypeP expected) {
        bool bare = false;
        if (TypeP ty = type_ref(*e.left, bare)) {
            if (is_error(ty)) return set(e, ty);
            if (ty->kind == TK::Enum) {
                const auto variants = P.enums[static_cast<std::size_t>(ty->decl)].variants;
                const std::string base = P.enums[static_cast<std::size_t>(ty->decl)].base;
                for (std::size_t v = 0; v < variants.size(); ++v) {
                    if (variants[v].name != e.text) continue;
                    e.kind = Expr::Kind::EnumCase; e.type_id = ty->decl; e.variant = static_cast<int>(v);
                    use(e.span, variant_def_of(ty->decl, v));
                    if (!variants[v].payload.empty())
                        err(e.span, "variant '" + base + "." + e.text + "' needs " + std::to_string(variants[v].payload.size()) + " payload value(s)",
                            "example: " + base + "." + e.text + "(...)");
                    TypeP result = ty;
                    if (bare && origin_of(ty) >= 0) {
                        TypeP exp = expected && expected->kind == TK::Optional ? expected->a : expected;
                        if (exp && exp->kind == TK::Enum && origin_of(exp) == origin_of(ty)) {
                            result = exp;
                        } else {
                            if (!exp || !is_error(exp))
                                err(e.span, "cannot infer the type arguments of '" + base + "." + e.text + "'",
                                    "annotate the expected type, for example: let value: " + P.enums[static_cast<std::size_t>(ty->decl)].name + " = " + base + "." + e.text);
                            return set(e, T.error_t());
                        }
                    }
                    e.type_id = result->decl;
                    return set(e, result);
                }
                err(e.span, "enum '" + (bare ? base : type_name(ty)) + "' has no variant named '" + e.text + "'");
                return set(e, T.error_t());
            }
            err(e.span, "'" + e.left->text + "." + e.text + "' is not a value", "static methods are called with parentheses");
            return set(e, T.error_t());
        }
        TypeP t = expr(*e.left, nullptr);
        member_site(e.span, t);
        if (is_error(t)) return set(e, t);
        if (t->kind == TK::Struct) {
            auto& st = P.structs[static_cast<std::size_t>(t->decl)];
            for (std::size_t i = 0; i < st.field_names.size(); ++i) {
                if (st.field_names[i] == e.text) {
                    e.field_index = static_cast<int>(i);
                    use(e.span, field_def_of(t->decl, i));
                    return set(e, st.field_types[i]);
                }
            }
            if (methods_of(t).count(e.text)) {
                err(e.span, "'" + e.text + "' is a method; call it with parentheses", "example: value." + e.text + "()");
                return set(e, T.error_t());
            }
        }
        // Built-in methods (String, arrays, maps, ...) are not values either.
        for (auto& m : members_of(P, t)) {
            if (m.is_method && m.name == e.text) {
                err(e.span, "'" + e.text + "' is a method; call it with parentheses",
                    "example: value." + e.text + "()" + (m.detail.empty() ? "" : ", where " + e.text + " is " + m.detail));
                return set(e, T.error_t());
            }
        }
        std::string help = member_hint(t, e.text);
        if (t->kind == TK::Optional) help = "the value may be null; unwrap it first with 'if let' or '?" "?'";
        if (t->kind == TK::Param) help = "values of a type parameter have no fields; use methods from a trait bound";
        if (is_tuple(t)) {
            const std::size_t n = P.structs[static_cast<std::size_t>(t->decl)].field_names.size();
            err(e.span, "tuple " + type_name(t) + " has no element " + (e.text.size() > 1 && e.text[0] == '_' ? e.text.substr(1) : e.text),
                "its elements are ." + std::string("0 to .") + std::to_string(n - 1));
            return set(e, T.error_t());
        }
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
                if (!is_error(k) && !has_builtin(k, B_Key)) { err(e.args[i]->span, "map keys must be Int, String, or Bool, not " + type_name(k)); kt = T.error_t(); }
            } else require(*e.args[i], k, kt, "map key");
            if (!vt) vt = v; else require(*e.args[i + 1], v, vt, "map value");
        }
        if (is_error(kt) || is_error(vt)) return set(e, T.error_t());
        return set(e, T.map(kt, vt));
    }

    TypeP struct_lit(Expr& e, TypeP expected) {
        TypeP ty = nullptr;
        bool bare = true;
        for (auto it = env_.rbegin(); it != env_.rend() && !ty; ++it) {
            if (auto f = it->find(e.text); f != it->end()) { ty = f->second.first; bare = false; use(e.span, f->second.second); }
        }
        if (!ty) {
            if (auto it = struct_index.find(e.text); it != struct_index.end()) {
                ty = P.structs[static_cast<std::size_t>(it->second)].type;
                use(e.span, struct_def_of(it->second));
            }
        }
        if (!ty || ty->kind != TK::Struct) {
            if (!is_error(ty))
                err(e.span, ty ? "'" + e.text + "' is " + type_name(ty) + ", not a struct"
                    : enum_index.count(e.text) ? "'" + e.text + "' is an enum; construct a variant like " + e.text + ".Variant"
                                               : "unknown struct '" + e.text + "'");
            for (auto& a : e.args) expr(*a, nullptr);
            return set(e, T.error_t());
        }
        std::vector<bool> evaluated(e.args.size(), false);
        const int origin = origin_of(ty);
        if (bare && origin >= 0) {
            const std::vector<std::string> names = P.structs[static_cast<std::size_t>(origin)].field_names;
            const std::vector<TypeP> types = P.structs[static_cast<std::size_t>(origin)].field_types;
            std::vector<InferItem> items;
            for (std::size_t i = 0; i < e.args.size(); ++i) {
                const auto f = std::find(names.begin(), names.end(), e.field_names[i]);
                if (f == names.end()) continue;
                items.push_back({e.args[i].get(), types[static_cast<std::size_t>(f - names.begin())], member_label(e.text, e.field_names[i])});
                evaluated[i] = true;
            }
            Subst sb; bool ok = true;
            ty = infer(items, ty, expected, gtypes_[{false, origin}].params, sb, e.span, "struct '" + e.text + "'", ok);
            if (is_error(ty)) {
                for (std::size_t i = 0; i < e.args.size(); ++i) if (!evaluated[i]) expr(*e.args[i], nullptr);
                return set(e, T.error_t());
            }
        }
        const int sid = ty->decl;
        const std::vector<std::string> field_names = P.structs[static_cast<std::size_t>(sid)].field_names;
        const std::vector<TypeP> field_types = P.structs[static_cast<std::size_t>(sid)].field_types;
        const std::string sname = P.structs[static_cast<std::size_t>(sid)].name;
        e.type_id = sid;
        std::vector<bool> seen(field_names.size(), false);
        e.indices.clear();
        for (std::size_t i = 0; i < e.args.size(); ++i) {
            const auto& fname = e.field_names[i];
            int fi = -1;
            for (std::size_t j = 0; j < field_names.size(); ++j) if (field_names[j] == fname) fi = static_cast<int>(j);
            e.indices.push_back(fi);
            if (fi < 0) {
                err(e.field_spans[i], "struct '" + sname + "' has no field named '" + fname + "'");
                if (!evaluated[i]) expr(*e.args[i], nullptr);
                continue;
            }
            use(e.field_spans[i], field_def_of(sid, static_cast<std::size_t>(fi)));
            if (seen[static_cast<std::size_t>(fi)]) err(e.field_spans[i], "field '" + fname + "' is specified more than once");
            seen[static_cast<std::size_t>(fi)] = true;
            if (evaluated[i]) continue;
            TypeP want = field_types[static_cast<std::size_t>(fi)];
            TypeP got = expr(*e.args[i], want);
            require(*e.args[i], got, want, member_label(sname, fname));
        }
        std::string missing;
        for (std::size_t j = 0; j < seen.size(); ++j) if (!seen[j]) missing += (missing.empty() ? "" : ", ") + field_names[j];
        if (!missing.empty()) err(e.span, "missing field(s) in '" + sname + "' literal: " + missing, "every field must be initialized");
        return set(e, ty);
    }

    TypeP lambda(Expr& e, TypeP expected) {
        FnDecl& f = *e.lambda;
        TypeP exp_fn = expected && expected->kind == TK::Fn ? expected : nullptr;
        FnInfo info;
        info.name = "<closure>"; info.qualified = "<closure>"; info.decl = &f; info.is_lambda = true;
        info.is_template = abstract_ > 0;
        for (std::size_t i = 0; i < f.params.size(); ++i) {
            TypeP pt;
            if (f.params[i].type) pt = resolve_type(f.params[i].type.get());
            else if (exp_fn && i < exp_fn->params.size() && !is_error(exp_fn->params[i])) pt = exp_fn->params[i];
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
            if (e.then_block) fix_block(*e.then_block);
            if (e.else_block) fix_block(*e.else_block);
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
            for (auto& t : m->traits) for (auto& f : t->methods) if (f->has_body) fix_block(f->body);
        }
        for (auto& d : P.generated_decls) fix_block(d->body);
    }

private:
    // ---- match
    // A block used as a value: its statements run in order and its last statement, an
    // expression, gives the value. A block that always leaves (return, break, continue, panic)
    // has no value and fits any type; `diverges` is set then.
    TypeP block_value(Block& b, TypeP expected, bool& diverges, const char* what) {
        diverges = false;
        push_scope(b.close);
        TypeP t = nullptr;
        if (!b.stmts.empty() && b.stmts.back()->kind == Stmt::Kind::If && has_else(*b.stmts.back())) {
            // A trailing `if ... else ...` statement is the block's value: `{ if c { a } else { b } }`.
            Stmt& s = *b.stmts.back();
            auto wrapped = std::make_unique<Stmt>();
            wrapped->kind = Stmt::Kind::Expr;
            wrapped->span = s.span;
            wrapped->expr = if_stmt_to_expr(s);
            b.stmts.back() = std::move(wrapped);
        }
        Stmt* last = b.stmts.empty() ? nullptr : b.stmts.back().get();
        if (last && last->kind == Stmt::Kind::Expr) {
            bool dead = false;
            for (std::size_t i = 0; i + 1 < b.stmts.size(); ++i) {
                if (dead) { warn(b.stmts[i]->span, "unreachable code"); dead = false; }
                stmt(*b.stmts[i]);
                const auto k = b.stmts[i]->kind;
                if (k == Stmt::Kind::Return || k == Stmt::Kind::Break || k == Stmt::Kind::Continue) dead = true;
            }
            if (dead) warn(last->span, "unreachable code");
            b.yields = true;
            t = expr(*last->expr, expected);
            if (is_terminating_call(*last->expr)) { b.yields = false; diverges = true; t = nullptr; }
        } else {
            block_body(b);
            if (terminates(b) || ends_in_jump(b)) diverges = true;
            else {
                err(b.close, std::string(what) + " used as a value must end with an expression",
                    "put the value last, for example: { let y = x * 2; y + 1 }");
                t = T.error_t();
            }
        }
        pop_scope();
        if (t && t->kind == TK::Void && !is_error(t) && !(expected && expected->kind == TK::Void)) {
            err(last ? last->span : b.close, std::string(what) + " used as a value ends with an expression that returns nothing");
            t = T.error_t();
        }
        return t;
    }
    static bool has_else(const Stmt& s) {
        if (s.else_block) return true;
        return s.else_if && s.else_if->kind == Stmt::Kind::If && has_else(*s.else_if);
    }
    static ExprP if_stmt_to_expr(Stmt& s) {
        auto e = std::make_unique<Expr>();
        e->kind = Expr::Kind::If;
        e->span = s.span;
        e->left = std::move(s.expr);
        e->then_block = std::make_unique<Block>(std::move(s.body));
        if (s.else_block) {
            e->else_block = std::move(s.else_block);
        } else {
            auto inner = std::make_unique<Stmt>();
            inner->kind = Stmt::Kind::Expr;
            inner->span = s.else_if->span;
            inner->expr = if_stmt_to_expr(*s.else_if);
            Block b;
            b.open = b.close = inner->span;
            b.stmts.push_back(std::move(inner));
            e->else_block = std::make_unique<Block>(std::move(b));
        }
        return e;
    }
    bool ends_in_jump(const Block& b) const {
        if (b.stmts.empty()) return false;
        const auto k = b.stmts.back()->kind;
        return k == Stmt::Kind::Break || k == Stmt::Kind::Continue;
    }
    // Joins one branch's type into the running result type of an `if` or `match` expression.
    // `null` in one branch and `T` in another give `T?`.
    void join_branch(TypeP& result, bool& saw_null, bool& failed, TypeP t, const Span& sp, const char* what) {
        if (!t) return;
        if (is_error(t)) { failed = true; return; }
        if (t->kind == TK::Null) { saw_null = true; return; }
        if (!result) { result = t; return; }
        if (assignable(t, result)) return;
        if (assignable(result, t)) { result = t; return; }
        err(sp, std::string(what) + " have different types: " + type_name(result) + " and " + type_name(t));
        failed = true;
    }
    TypeP finish_branches(Expr& e, TypeP result, bool saw_null, bool failed, TypeP expected) {
        if (failed) return set(e, T.error_t());
        if (saw_null) {
            if (!result) result = expected && expected->kind == TK::Optional ? expected : T.null_t();
            else if (result->kind != TK::Optional) result = T.optional(result);
        }
        if (!result) result = expected ? expected : T.void_t();
        if (expected && assignable(result, expected)) result = expected;
        return set(e, result);
    }

    TypeP if_expr(Expr& e, TypeP expected) {
        TypeP c = expr(*e.left, T.bool_t());
        if (!is_error(c) && c->kind != TK::Bool) bool_condition_error(*e.left, c);
        TypeP result = nullptr;
        bool saw_null = false, failed = false, d1 = false, d2 = false;
        TypeP a = block_value(*e.then_block, expected, d1, "an 'if' branch");
        join_branch(result, saw_null, failed, a, e.then_block->close, "'if' branches");
        TypeP b = block_value(*e.else_block, result ? result : expected, d2, "an 'else' branch");
        join_branch(result, saw_null, failed, b, e.else_block->close, "'if' branches");
        return finish_branches(e, result, saw_null, failed, expected);
    }

    TypeP match_expr(Expr& e, TypeP expected) {
        TypeP st = expr(*e.left, nullptr);
        e.temp_slot = ctx->next_slot++;
        // A match written as a statement, or whose value nobody wants, runs its block arms for
        // their effects; otherwise each block arm yields its last expression.
        const bool statement = e.value_unused || (expected && expected->kind == TK::Void);
        TypeP result = nullptr;
        bool saw_null = false, failed = false;
        for (auto& arm : e.arms) {
            push_scope(arm.block ? arm.block->close : arm.span);
            pattern(*arm.pattern, st);
            if (arm.guard) {
                TypeP g = expr(*arm.guard, T.bool_t());
                if (!is_error(g) && g->kind != TK::Bool) err(arm.guard->span, "match guard must be Bool, found " + type_name(g));
            }
            if (arm.block && statement) {
                block_body(*arm.block);
            } else if (arm.block) {
                bool diverges = false;
                TypeP t = block_value(*arm.block, result ? result : expected, diverges, "a match arm");
                join_branch(result, saw_null, failed, t, arm.block->close, "match arms");
            } else {
                TypeP t = expr(*arm.expr, result ? result : expected);
                if (statement || is_terminating_call(*arm.expr)) { pop_scope(); continue; }
                join_branch(result, saw_null, failed, t, arm.expr->span, "match arms");
            }
            pop_scope();
        }
        if (!is_error(st)) exhaustiveness(e, st);
        if (statement) return set(e, T.void_t());
        return finish_branches(e, result, saw_null, failed, expected);
    }

    void pattern(Pattern& p, TypeP t) {
        p.type = t;
        if (is_error(t)) {
            if (p.kind == Pattern::Kind::Binding) {
                const int id = declare(p.name, T.error_t(), false, p.span);
                syms[static_cast<std::size_t>(id)].used = true;
                p.slot = syms[static_cast<std::size_t>(id)].slot;
            }
            if (p.kind == Pattern::Kind::Or) {
                if (!p.subpatterns.empty()) pattern(*p.subpatterns[0], T.error_t());
                return;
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
            case Pattern::Kind::Tuple: {
                if (!is_tuple(t)) {
                    err(p.span, "tuple pattern cannot match a value of type " + type_name(t));
                    for (auto& sp : p.subpatterns) pattern(*sp, T.error_t());
                    return;
                }
                const std::vector<TypeP> elems = P.structs[static_cast<std::size_t>(t->decl)].field_types;
                if (elems.size() != p.subpatterns.size()) {
                    err(p.span, "tuple pattern has " + std::to_string(p.subpatterns.size()) + " elements, but the value " +
                                    type_name(t) + " has " + std::to_string(elems.size()));
                    for (auto& sp : p.subpatterns) pattern(*sp, T.error_t());
                    return;
                }
                for (std::size_t i = 0; i < elems.size(); ++i) pattern(*p.subpatterns[i], elems[i]);
                return;
            }
            case Pattern::Kind::Struct: {
                if (!struct_pattern_fields(p, t)) {
                    for (auto& sp : p.subpatterns) if (sp) pattern(*sp, T.error_t());
                    return;
                }
                const std::vector<TypeP> fts = P.structs[static_cast<std::size_t>(t->decl)].field_types;
                for (std::size_t i = 0; i < fts.size(); ++i) pattern(*p.subpatterns[i], fts[i]);
                return;
            }
            case Pattern::Kind::Range:
                if (t->kind != TK::Int) { err(p.span, "range pattern cannot match a value of type " + type_name(t)); return; }
                if (p.range_inclusive ? p.int_value > p.range_hi : p.int_value >= p.range_hi)
                    err(p.span, "range pattern matches no values", p.range_inclusive ? "the lower bound must not exceed the upper bound"
                                                                                      : "the lower bound must be below the upper bound; use '..=' to include it");
                return;
            case Pattern::Kind::Or: {
                // Every alternative binds the same names with the same types; the bindings share
                // the first alternative's slots, so the arm body sees one variable per name.
                pattern(*p.subpatterns[0], t);
                std::vector<Pattern*> first;
                bindings_of(*p.subpatterns[0], first);
                for (std::size_t a = 1; a < p.subpatterns.size(); ++a) {
                    Pattern& alt = *p.subpatterns[a];
                    push_scope(alt.span);
                    pattern(alt, t);
                    std::vector<Pattern*> mine;
                    bindings_of(alt, mine);
                    for (Pattern* b : mine) {
                        Pattern* match = nullptr;
                        for (Pattern* f : first) if (f->name == b->name) match = f;
                        if (!match) { err(b->span, "'" + b->name + "' is bound in this alternative but not in the first one", "every alternative of a '|' pattern must bind the same names"); continue; }
                        if (!is_error(match->type) && !is_error(b->type) && match->type != b->type)
                            err(b->span, "'" + b->name + "' has type " + type_name(b->type) + " here but " + type_name(match->type) + " in the first alternative");
                        b->slot = match->slot;
                    }
                    for (Pattern* f : first) {
                        bool found = false;
                        for (Pattern* b : mine) if (b->name == f->name) found = true;
                        if (!found) err(alt.span, "this alternative does not bind '" + f->name + "'", "every alternative of a '|' pattern must bind the same names");
                    }
                    for (auto& [name, id] : ctx->scopes.back()) { (void)name; syms[static_cast<std::size_t>(id)].used = true; }
                    pop_scope();
                }
                return;
            }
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
                // On a mismatch the payload patterns still declare their names (as errors), so
                // the arm body does not report them as unknown.
                if (t->kind != TK::Enum) {
                    err(p.span, "variant pattern '" + p.name + "' cannot match a value of type " + type_name(t));
                    for (auto& sp : p.subpatterns) pattern(*sp, T.error_t());
                    return;
                }
                const EnumInfo& en = P.enums[static_cast<std::size_t>(t->decl)];
                if (!p.enum_name.empty() && p.enum_name != en.base && !(p.enum_name == "Self" && !env_.empty() && env_.back().count("Self"))) {
                    err(p.span, "pattern names enum '" + p.enum_name + "' but the value is " + en.name);
                    for (auto& sp : p.subpatterns) pattern(*sp, T.error_t());
                    return;
                }
                for (std::size_t v = 0; v < en.variants.size(); ++v) {
                    if (en.variants[v].name != p.name) continue;
                    p.variant_index = static_cast<int>(v);
                    use(p.span, variant_def_of(t->decl, v));
                    const std::vector<TypeP> payload = en.variants[v].payload;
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

    static void bindings_of(Pattern& p, std::vector<Pattern*>& out) {
        if (p.kind == Pattern::Kind::Binding) { if (p.name != "_") out.push_back(&p); return; }
        if (p.kind == Pattern::Kind::Or) { if (!p.subpatterns.empty()) bindings_of(*p.subpatterns[0], out); return; }
        for (auto& sp : p.subpatterns) bindings_of(*sp, out);
    }

    // Pattern usefulness (Maranget, "Warnings for pattern matching", JFP 2007), specialised to
    // Kuro's constructors: enum variants, Bool, null, and literal Int/String values.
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
            case Pattern::Kind::Tuple: case Pattern::Kind::Struct: c.kind = 5; return true;
            default: return false;
        }
    }
    static bool same(const Ctor& a, const Ctor& b) { return a.kind == b.kind && a.i == b.i && a.s == b.s; }
    std::size_t ctor_arity(const Ctor& c, TypeP t) const {
        if (c.kind == 0 && t && t->kind == TK::Enum) return P.enums[static_cast<std::size_t>(t->decl)].variants[static_cast<std::size_t>(c.i)].payload.size();
        if (c.kind == 5 && t && t->kind == TK::Struct) return P.structs[static_cast<std::size_t>(t->decl)].field_types.size();
        return 0;
    }
    std::vector<TypeP> ctor_types(const Ctor& c, TypeP t) const {
        if (c.kind == 0 && t && t->kind == TK::Enum) return P.enums[static_cast<std::size_t>(t->decl)].variants[static_cast<std::size_t>(c.i)].payload;
        if (c.kind == 5 && t && t->kind == TK::Struct) return P.structs[static_cast<std::size_t>(t->decl)].field_types;
        return {};
    }
    bool complete_signature(const std::vector<Ctor>& seen, TypeP t, std::vector<Ctor>& all) const {
        all.clear();
        if (!t) return false;
        if (t->kind == TK::Enum) {
            for (std::size_t v = 0; v < P.enums[static_cast<std::size_t>(t->decl)].variants.size(); ++v) { Ctor c; c.kind = 0; c.i = static_cast<std::int64_t>(v); all.push_back(c); }
        } else if (t->kind == TK::Bool) {
            Ctor f; f.kind = 1; f.i = 0; Ctor tr; tr.kind = 1; tr.i = 1; all = {f, tr};
        } else if (t->kind == TK::Struct) {
            Ctor c; c.kind = 5; all = {c};
        } else return false;
        for (auto& c : all) {
            bool found = false;
            for (auto& s : seen) if (same(s, c)) found = true;
            if (!found) return false;
        }
        return true;
    }
    // Rows whose first pattern is `a | b` become one row per alternative.
    static std::vector<Row> expand(const std::vector<Row>& m) {
        std::vector<Row> out;
        for (auto& row : m) {
            if (!row.empty() && row[0] && row[0]->kind == Pattern::Kind::Or) {
                std::vector<Row> alts;
                for (auto& alt : row[0]->subpatterns) {
                    Row r = row;
                    r[0] = alt.get();
                    alts.push_back(std::move(r));
                }
                for (auto& r : expand(alts)) out.push_back(std::move(r));
            } else {
                out.push_back(row);
            }
        }
        return out;
    }
    static std::vector<Row> specialize(const std::vector<Row>& m0, const Ctor& c, std::size_t arity) {
        const std::vector<Row> m = expand(m0);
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
    static std::vector<Row> default_matrix(const std::vector<Row>& m0) {
        const std::vector<Row> m = expand(m0);
        std::vector<Row> out;
        for (auto& row : m) if (is_wild(row[0])) out.emplace_back(row.begin() + 1, row.end());
        return out;
    }
    bool useful(const std::vector<Row>& m0, const Row& q, const std::vector<TypeP>& types, int depth = 0) const {
        if (depth > 64) return false;
        if (q.empty()) return m0.empty();
        if (q[0] && q[0]->kind == Pattern::Kind::Or) {
            for (auto& alt : q[0]->subpatterns) {
                Row q2 = q;
                q2[0] = alt.get();
                if (useful(m0, q2, types, depth + 1)) return true;
            }
            return false;
        }
        const std::vector<Row> m = expand(m0);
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
            add_methods(program.structs[static_cast<std::size_t>(st.origin >= 0 ? st.origin : t->decl)].methods);
            break;
        }
        case TK::Enum: {
            const int o = program.enums[static_cast<std::size_t>(t->decl)].origin;
            add_methods(program.enums[static_cast<std::size_t>(o >= 0 ? o : t->decl)].methods);
            break;
        }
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
    if (t->kind == TK::Int || t->kind == TK::Float || t->kind == TK::Bool || t->kind == TK::String) {
        if (auto pm = program.primitive_methods.find(type_name(t)); pm != program.primitive_methods.end()) add_methods(pm->second);
    }
    return out;
}

} // namespace kuro
