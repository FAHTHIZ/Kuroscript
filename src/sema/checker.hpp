// Name resolution, static type checking, and the analysed program model.
#pragma once

#include "frontend/ast.hpp"
#include "sema/builtins.hpp"
#include "sema/types.hpp"

#include <map>
#include <memory>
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
};

struct StructInfo {
    std::string name;
    std::vector<std::string> field_names;
    std::vector<TypeP> field_types;
    std::map<std::string, int> methods;
    StructDecl* decl = nullptr;
    TypeP type = nullptr;
};

struct VariantInfo { std::string name; std::vector<TypeP> payload; };
struct EnumInfo {
    std::string name;
    std::vector<VariantInfo> variants;
    std::map<std::string, int> methods;
    EnumDecl* decl = nullptr;
    TypeP type = nullptr;
};

struct ConstInfo { std::string name; TypeP type = nullptr; ConstValue value; ConstDecl* decl = nullptr; };

// Tooling records consumed by the language server and documentation generator.
enum class SymKind { Function, Method, Struct, Enum, Variant, Field, Const, Local, Param };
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
    std::vector<FnInfo> fns;
    std::vector<StructInfo> structs;
    std::vector<EnumInfo> enums;
    std::vector<ConstInfo> consts;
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
