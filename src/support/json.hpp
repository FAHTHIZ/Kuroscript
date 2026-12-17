// Minimal JSON value, parser and serializer (RFC 8259) for the language server protocol.
// Numbers are doubles; object member order is preserved.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace kuro::json {

class Value {
public:
    enum class Kind { Null, Bool, Number, String, Array, Object };

    Value() = default;
    Value(std::nullptr_t) {}
    Value(bool b) : kind_(Kind::Bool), b_(b) {}
    Value(int n) : kind_(Kind::Number), n_(n) {}
    Value(std::int64_t n) : kind_(Kind::Number), n_(static_cast<double>(n)) {}
    Value(std::size_t n) : kind_(Kind::Number), n_(static_cast<double>(n)) {}
    Value(double n) : kind_(Kind::Number), n_(n) {}
    Value(const char* s) : kind_(Kind::String), s_(s) {}
    Value(std::string s) : kind_(Kind::String), s_(std::move(s)) {}

    static Value array() { Value v; v.kind_ = Kind::Array; return v; }
    static Value object() { Value v; v.kind_ = Kind::Object; return v; }

    Kind kind() const { return kind_; }
    bool is_null() const { return kind_ == Kind::Null; }
    bool is_string() const { return kind_ == Kind::String; }
    bool is_number() const { return kind_ == Kind::Number; }
    bool is_object() const { return kind_ == Kind::Object; }
    bool is_array() const { return kind_ == Kind::Array; }

    bool as_bool() const { return kind_ == Kind::Bool && b_; }
    double as_number() const { return kind_ == Kind::Number ? n_ : 0; }
    int as_int() const { return static_cast<int>(as_number()); }
    const std::string& as_string() const { static const std::string empty; return kind_ == Kind::String ? s_ : empty; }

    // Arrays
    std::vector<Value>& items() { return arr_; }
    const std::vector<Value>& items() const { return arr_; }
    Value& push(Value v) { kind_ = Kind::Array; arr_.push_back(std::move(v)); return arr_.back(); }

    // Objects: get() returns a null value for missing keys.
    const Value& get(const std::string& key) const;
    bool has(const std::string& key) const;
    Value& set(const std::string& key, Value v);
    const std::vector<std::pair<std::string, Value>>& members() const { return obj_; }

    std::string dump() const;

private:
    void dump_to(std::string& out) const;

    Kind kind_ = Kind::Null;
    bool b_ = false;
    double n_ = 0;
    std::string s_;
    std::vector<Value> arr_;
    std::vector<std::pair<std::string, Value>> obj_;
};

// Parses `text`; on failure returns false and sets `error`.
bool parse(const std::string& text, Value& out, std::string& error);

} // namespace kuro::json
