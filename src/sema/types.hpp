// Semantic types. Types are interned, so equality is pointer equality.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace kuro {

// Param is a generic type parameter (only inside generic declarations; never reaches the backends).
enum class TK { Int, Float, Bool, String, Void, Null, Array, Map, Optional, Struct, Enum, Fn, Param, Error };

struct Type {
    TK kind = TK::Error;
    const Type* a = nullptr;           // Array elem / Map key / Optional inner / Fn return
    const Type* b = nullptr;           // Map value
    std::vector<const Type*> params;   // Fn params
    int decl = -1;                     // Struct/Enum index, or type parameter id
    std::string name;                  // Struct/Enum/parameter name
    bool has_param = false;            // mentions a type parameter (see contains_param)
};
using TypeP = const Type*;

class TypeTable {
public:
    TypeTable();
    TypeP int_t() const { return int_; }
    TypeP float_t() const { return float_; }
    TypeP bool_t() const { return bool_; }
    TypeP string_t() const { return string_; }
    TypeP void_t() const { return void_; }
    TypeP null_t() const { return null_; }
    TypeP error_t() const { return error_; }
    TypeP array(TypeP elem);
    TypeP map(TypeP key, TypeP value);
    TypeP optional(TypeP inner);
    TypeP fn(std::vector<TypeP> params, TypeP ret);
    TypeP nominal(TK kind, int decl, const std::string& name, bool has_param = false);
    TypeP param(int id, const std::string& name) { return nominal(TK::Param, id, name, true); }

private:
    TypeP intern(Type t);
    std::map<std::string, std::unique_ptr<Type>> table_;
    TypeP int_, float_, bool_, string_, void_, null_, error_;
};

std::string type_name(TypeP t);
std::string type_key(const Type& t);
// Whether a type mentions a generic type parameter anywhere (directly or via a generic instance).
inline bool contains_param(TypeP t) { return t && t->has_param; }
inline bool is_numeric(TypeP t) { return t && (t->kind == TK::Int || t->kind == TK::Float); }
inline bool is_error(TypeP t) { return !t || t->kind == TK::Error; }
// Types usable as map keys and in ordered comparisons of keys.
inline bool is_key_type(TypeP t) { return t && (t->kind == TK::Int || t->kind == TK::String || t->kind == TK::Bool); }

} // namespace kuro
