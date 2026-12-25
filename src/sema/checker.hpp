// Name resolution, static type checking, and the analysed program model.
#pragma once

#include "frontend/ast.hpp"
#include "sema/builtins.hpp"
#include "sema/types.hpp"

#include <deque>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace kuro {

struct ConstValue {
    TK kind = TK::Error;
    std::int64_t i = 0;
    double f = 0;
    bool b = false;
    std::string s;
};

struct FnInfo {
    std::string name;        // simple name
    std::string qualified;   // Type.method for methods
    std::vector<TypeP> params;
    TypeP ret = nullptr;
    FnDecl* decl = nullptr;
    int owner = -1;          // struct or enum index for methods
    bool owner_is_enum = false;
    bool has_self = false;
    bool self_mut = false;
    bool is_lambda = false;
    TypeP self_type = nullptr;
    // Generic templates (and closures inside them) are checked against their bounds but never
    // lowered; each use with concrete type arguments gets its own instance (monomorphization).
    bool is_template = false;
    int instance_of = -1;            // template function index for instances
    std::vector<TypeP> type_args;    // instance type arguments
};

struct StructInfo {
    std::string name;
    std::vector<std::string> field_names;
    std::vector<TypeP> field_types;
    std::map<std::string, int> methods;
    StructDecl* decl = nullptr;
    TypeP type = nullptr;
    std::string base;                // declared name without type arguments (used when printing values)
    int origin = -1;                 // generic structs: index of the template (its own index for the template)
    std::vector<TypeP> type_args;    // generic instances: type arguments
    bool is_template = false;        // mentions type parameters; never lowered
};

struct VariantInfo { std::string name; std::vector<TypeP> payload; };
struct EnumInfo {
    std::string name;
    std::vector<VariantInfo> variants;
    std::map<std::string, int> methods;
    EnumDecl* decl = nullptr;
    TypeP type = nullptr;
    std::string base;
    int origin = -1;
    std::vector<TypeP> type_args;
    bool is_template = false;
};

struct TraitInfo { std::string name; TraitDecl* decl = nullptr; std::vector<std::string> methods; };

struct ConstInfo { std::string name; TypeP type = nullptr; ConstValue value; ConstDecl* decl = nullptr; };

// Tooling records consumed by the language server and documentation generator.
enum class SymKind { Function, Method, Struct, Enum, Variant, Field, Const, Local, Param, Trait, TypeParam };
struct SymbolDef {
    std::string name;
    SymKind kind = SymKind::Local;
    std::string detail;  // signature or type
    std::string doc;
    Span span;
    Span scope_end;      // locals: end of enclosing block
    int owner = -1;      // for fields/methods: def index of the owning type
};
struct SymbolUse { Span span; int def = -1; };
struct MemberSite { Span span; TypeP receiver = nullptr; };

struct Program {
    TypeTable types;
    std::vector<std::unique_ptr<Module>> modules; // modules[0] is the root
    // Deques: generic instantiation appends while references to existing entries are live.
    std::deque<FnInfo> fns;
    std::deque<StructInfo> structs;
    std::deque<EnumInfo> enums;
    std::vector<TraitInfo> traits;
    std::vector<ConstInfo> consts;
    // Methods added to Int, Float, Bool and String by trait implementations, keyed by type name.
    std::map<std::string, std::map<std::string, int>> primitive_methods;
    // Declarations synthesized by the checker (generic instances, provided trait methods).
    std::vector<std::unique_ptr<FnDecl>> generated_decls;
    std::vector<TestDecl*> tests;
    int main_slots = 0;
    int user_main = -1;

    std::vector<SymbolDef> defs;
    std::vector<SymbolUse> uses;
    std::vector<MemberSite> member_sites;

    Module& root() { return *modules.front(); }
};

struct CheckOptions {
    bool warn_unused = true;
    // Files of the built-in prelude. Their type parameters (T, E, ...) may share a name with a
    // program's own types, since a type parameter shadows a type of the same name.
    std::set<int> builtin_files;
};

// Type checks the program in place. Returns false if errors were reported.
bool check_program(Program& program, DiagnosticBag& diags, CheckOptions options = {});

// Member names (fields and methods, including built-ins) available on a type; used for completion.
struct MemberInfo { std::string name; std::string detail; bool is_method = false; };
std::vector<MemberInfo> members_of(const Program& program, TypeP type);

// Free built-in functions with their signatures, used for completion and docs.
struct BuiltinSig { const char* name; const char* signature; const char* doc; };
const std::vector<BuiltinSig>& builtin_function_list();

std::string const_to_string(const ConstValue& v);

} // namespace kuro
