#include "support/json.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace kuro::json {

const Value& Value::get(const std::string& key) const {
    static const Value null_value;
    for (auto& [k, v] : obj_)
        if (k == key) return v;
    return null_value;
}

bool Value::has(const std::string& key) const {
    for (auto& [k, v] : obj_)
        if (k == key) return true;
    return false;
}

Value& Value::set(const std::string& key, Value v) {
    kind_ = Kind::Object;
    for (auto& [k, old] : obj_)
        if (k == key) { old = std::move(v); return old; }
    obj_.emplace_back(key, std::move(v));
    return obj_.back().second;
}

static void dump_string(const std::string& s, std::string& out) {
    out += '"';
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    out += '"';
}

void Value::dump_to(std::string& out) const {
    switch (kind_) {
        case Kind::Null: out += "null"; break;
        case Kind::Bool: out += b_ ? "true" : "false"; break;
        case Kind::Number: {
            if (!std::isfinite(n_)) { out += "null"; break; }
            char buf[32];
            if (n_ == std::floor(n_) && std::fabs(n_) < 1e15) std::snprintf(buf, sizeof buf, "%.0f", n_);
            else std::snprintf(buf, sizeof buf, "%.17g", n_);
            out += buf;
            break;
        }
        case Kind::String: dump_string(s_, out); break;
        case Kind::Array:
            out += '[';
            for (std::size_t i = 0; i < arr_.size(); ++i) {
                if (i) out += ',';
                arr_[i].dump_to(out);
            }
            out += ']';
            break;
        case Kind::Object:
            out += '{';
            for (std::size_t i = 0; i < obj_.size(); ++i) {
                if (i) out += ',';
                dump_string(obj_[i].first, out);
                out += ':';
                obj_[i].second.dump_to(out);
            }
            out += '}';
            break;
    }
}

std::string Value::dump() const {
    std::string out;
    dump_to(out);
    return out;
}

namespace {

class Parser {
public:
    explicit Parser(const std::string& t) : t_(t) {}

    bool run(Value& out, std::string& error) {
        ws();
        if (!value(out, 0)) { error = err_.empty() ? "invalid JSON" : err_; return false; }
        ws();
        if (p_ != t_.size()) { error = "trailing characters after JSON value"; return false; }
        return true;
    }

private:
    static constexpr int kMaxDepth = 256;

    void ws() { while (p_ < t_.size() && (t_[p_] == ' ' || t_[p_] == '\t' || t_[p_] == '\n' || t_[p_] == '\r')) ++p_; }
    bool fail(const char* m) { if (err_.empty()) err_ = std::string(m) + " at offset " + std::to_string(p_); return false; }
    bool lit(const char* w) {
        std::size_t i = 0;
        for (; w[i]; ++i)
            if (p_ + i >= t_.size() || t_[p_ + i] != w[i]) return false;
        p_ += i;
        return true;
    }

    bool value(Value& out, int depth) {
        if (depth > kMaxDepth) return fail("nesting too deep");
        if (p_ >= t_.size()) return fail("unexpected end of input");
        const char c = t_[p_];
        if (c == '{') return object(out, depth);
        if (c == '[') return array(out, depth);
        if (c == '"') { std::string s; if (!string(s)) return false; out = Value(std::move(s)); return true; }
        if (lit("true")) { out = Value(true); return true; }
        if (lit("false")) { out = Value(false); return true; }
        if (lit("null")) { out = Value(); return true; }
        return number(out);
    }

    bool object(Value& out, int depth) {
        ++p_;
        out = Value::object();
        ws();
        if (p_ < t_.size() && t_[p_] == '}') { ++p_; return true; }
        for (;;) {
            ws();
            std::string key;
            if (p_ >= t_.size() || t_[p_] != '"' || !string(key)) return fail("expected object key");
            ws();
            if (p_ >= t_.size() || t_[p_] != ':') return fail("expected ':'");
            ++p_;
            ws();
            Value v;
            if (!value(v, depth + 1)) return false;
            out.set(key, std::move(v));
            ws();
            if (p_ < t_.size() && t_[p_] == ',') { ++p_; continue; }
            if (p_ < t_.size() && t_[p_] == '}') { ++p_; return true; }
            return fail("expected ',' or '}'");
        }
    }

    bool array(Value& out, int depth) {
        ++p_;
        out = Value::array();
        ws();
        if (p_ < t_.size() && t_[p_] == ']') { ++p_; return true; }
        for (;;) {
            ws();
            Value v;
            if (!value(v, depth + 1)) return false;
            out.push(std::move(v));
            ws();
            if (p_ < t_.size() && t_[p_] == ',') { ++p_; continue; }
            if (p_ < t_.size() && t_[p_] == ']') { ++p_; return true; }
            return fail("expected ',' or ']'");
        }
    }

    static void utf8(std::string& s, std::uint32_t cp) {
        if (cp < 0x80) s += static_cast<char>(cp);
        else if (cp < 0x800) { s += static_cast<char>(0xC0 | (cp >> 6)); s += static_cast<char>(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) {
            s += static_cast<char>(0xE0 | (cp >> 12)); s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            s += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            s += static_cast<char>(0xF0 | (cp >> 18)); s += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); s += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    bool hex4(std::uint32_t& v) {
        if (p_ + 4 > t_.size()) return fail("truncated \\u escape");
        v = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = t_[p_++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<std::uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<std::uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= static_cast<std::uint32_t>(c - 'A' + 10);
            else return fail("invalid \\u escape");
        }
        return true;
    }

    bool string(std::string& s) {
        ++p_; // opening quote
        while (p_ < t_.size()) {
            const char c = t_[p_++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return fail("control character in string");
            if (c != '\\') { s += c; continue; }
            if (p_ >= t_.size()) break;
            const char e = t_[p_++];
            switch (e) {
                case '"': s += '"'; break;
                case '\\': s += '\\'; break;
                case '/': s += '/'; break;
                case 'b': s += '\b'; break;
                case 'f': s += '\f'; break;
                case 'n': s += '\n'; break;
                case 'r': s += '\r'; break;
                case 't': s += '\t'; break;
                case 'u': {
                    std::uint32_t cp;
                    if (!hex4(cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF && p_ + 1 < t_.size() && t_[p_] == '\\' && t_[p_ + 1] == 'u') {
                        p_ += 2;
                        std::uint32_t lo;
                        if (!hex4(lo)) return false;
                        if (lo >= 0xDC00 && lo <= 0xDFFF) cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        else { utf8(s, 0xFFFD); cp = lo; }
                    } else if (cp >= 0xD800 && cp <= 0xDFFF) {
                        cp = 0xFFFD; // lone surrogate
                    }
                    utf8(s, cp);
                    break;
                }
                default: return fail("invalid escape");
            }
        }
        return fail("unterminated string");
    }

    bool number(Value& out) {
        const std::size_t start = p_;
        if (p_ < t_.size() && t_[p_] == '-') ++p_;
        auto digits = [&] { const std::size_t s = p_; while (p_ < t_.size() && t_[p_] >= '0' && t_[p_] <= '9') ++p_; return p_ > s; };
        if (!digits()) return fail("invalid value");
        if (p_ < t_.size() && t_[p_] == '.') { ++p_; if (!digits()) return fail("invalid number"); }
        if (p_ < t_.size() && (t_[p_] == 'e' || t_[p_] == 'E')) {
            ++p_;
            if (p_ < t_.size() && (t_[p_] == '+' || t_[p_] == '-')) ++p_;
            if (!digits()) return fail("invalid number");
        }
        out = Value(std::strtod(t_.substr(start, p_ - start).c_str(), nullptr));
        return true;
    }

    const std::string& t_;
    std::size_t p_ = 0;
    std::string err_;
};

} // namespace

bool parse(const std::string& text, Value& out, std::string& error) {
    Parser p(text);
    return p.run(out, error);
}

} // namespace kuro::json
