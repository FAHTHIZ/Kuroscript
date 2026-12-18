#include "sema/types.hpp"

namespace kuro {

std::string type_key(const Type& t) {
    switch (t.kind) {
        case TK::Int: return "Int";
        case TK::Float: return "Float";
        case TK::Bool: return "Bool";
        case TK::String: return "String";
        case TK::Void: return "Void";
        case TK::Null: return "Null";
        case TK::Error: return "<error>";
        case TK::Array: return "[" + type_key(*t.a) + "]";
        case TK::Map: return "[" + type_key(*t.a) + ": " + type_key(*t.b) + "]";
        case TK::Optional: return type_key(*t.a) + "?";
        case TK::Struct: return "struct#" + std::to_string(t.decl) + ":" + t.name;
        case TK::Enum: return "enum#" + std::to_string(t.decl) + ":" + t.name;
        case TK::Param: return "param#" + std::to_string(t.decl) + ":" + t.name;
        case TK::Fn: {
            std::string s = "fn(";
            for (std::size_t i = 0; i < t.params.size(); ++i) {
                if (i) s += ", ";
                s += type_key(*t.params[i]);
            }
            return s + ") -> " + type_key(*t.a);
        }
    }
    return "?";
}

std::string type_name(TypeP t) {
    if (!t) return "<unknown>";
    switch (t->kind) {
        case TK::Struct: case TK::Enum: case TK::Param: return t->name;
        case TK::Null: return "null";
        case TK::Array: return "[" + type_name(t->a) + "]";
        case TK::Map: return "[" + type_name(t->a) + ": " + type_name(t->b) + "]";
        case TK::Optional: return t->a->kind == TK::Fn ? "(" + type_name(t->a) + ")?" : type_name(t->a) + "?";
        case TK::Fn: {
            std::string s = "fn(";
            for (std::size_t i = 0; i < t->params.size(); ++i) {
                if (i) s += ", ";
                s += type_name(t->params[i]);
            }
            s += ")";
            if (t->a->kind != TK::Void) s += " -> " + type_name(t->a);
            return s;
        }
        default: return type_key(*t);
    }
}

TypeTable::TypeTable() {
    Type t;
    t.kind = TK::Int; int_ = intern(t);
    t.kind = TK::Float; float_ = intern(t);
    t.kind = TK::Bool; bool_ = intern(t);
    t.kind = TK::String; string_ = intern(t);
    t.kind = TK::Void; void_ = intern(t);
    t.kind = TK::Null; null_ = intern(t);
    t.kind = TK::Error; error_ = intern(t);
}

TypeP TypeTable::intern(Type t) {
    const std::string key = type_key(t);
    auto it = table_.find(key);
    if (it != table_.end()) return it->second.get();
    auto owned = std::make_unique<Type>(std::move(t));
    TypeP result = owned.get();
    table_.emplace(key, std::move(owned));
    return result;
}

TypeP TypeTable::array(TypeP elem) {
    Type t; t.kind = TK::Array; t.a = elem; t.has_param = contains_param(elem); return intern(std::move(t));
}
TypeP TypeTable::map(TypeP key, TypeP value) {
    Type t; t.kind = TK::Map; t.a = key; t.b = value; t.has_param = contains_param(key) || contains_param(value);
    return intern(std::move(t));
}
TypeP TypeTable::optional(TypeP inner) {
    if (inner->kind == TK::Optional || inner->kind == TK::Error) return inner;
    Type t; t.kind = TK::Optional; t.a = inner; t.has_param = contains_param(inner); return intern(std::move(t));
}
TypeP TypeTable::fn(std::vector<TypeP> params, TypeP ret) {
    Type t; t.kind = TK::Fn; t.params = std::move(params); t.a = ret;
    t.has_param = contains_param(ret);
    for (TypeP p : t.params) t.has_param = t.has_param || contains_param(p);
    return intern(std::move(t));
}
TypeP TypeTable::nominal(TK kind, int decl, const std::string& name, bool has_param) {
    Type t; t.kind = kind; t.decl = decl; t.name = name; t.has_param = has_param; return intern(std::move(t));
}

} // namespace kuro
