// Kuro runtime core shared verbatim by the bytecode VM and generated native code.
// Keep this header self-contained (standard library only): it is embedded into every
// native build so both backends share one definition of arithmetic and formatting.
#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace kr {

inline bool add_overflow(std::int64_t a, std::int64_t b, std::int64_t* out) {
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_add_overflow(a, b, out);
#else
    if ((b > 0 && a > (std::numeric_limits<std::int64_t>::max)() - b) ||
        (b < 0 && a < (std::numeric_limits<std::int64_t>::min)() - b)) return true;
    *out = a + b; return false;
#endif
}
inline bool sub_overflow(std::int64_t a, std::int64_t b, std::int64_t* out) {
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_sub_overflow(a, b, out);
#else
    if ((b < 0 && a > (std::numeric_limits<std::int64_t>::max)() + b) ||
        (b > 0 && a < (std::numeric_limits<std::int64_t>::min)() + b)) return true;
    *out = a - b; return false;
#endif
}
// Bit shifts on Int. The amount must be in 0..63 (callers check). `<<` drops bits shifted out
// past bit 63; `>>` is arithmetic (copies the sign bit).
inline std::int64_t shl_bits(std::int64_t a, std::int64_t n) {
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(a) << n);
}
inline std::int64_t shr_bits(std::int64_t a, std::int64_t n) {
    return a < 0 ? ~static_cast<std::int64_t>(static_cast<std::uint64_t>(~a) >> n)
                 : static_cast<std::int64_t>(static_cast<std::uint64_t>(a) >> n);
}
inline bool mul_overflow(std::int64_t a, std::int64_t b, std::int64_t* out) {
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_mul_overflow(a, b, out);
#else
    if (a == 0 || b == 0) { *out = 0; return false; }
    const std::int64_t mx = (std::numeric_limits<std::int64_t>::max)();
    const std::int64_t mn = (std::numeric_limits<std::int64_t>::min)();
    if (a == -1) { if (b == mn) return true; *out = -b; return false; }
    if (b == -1) { if (a == mn) return true; *out = -a; return false; }
    if (a > 0 ? (b > 0 ? a > mx / b : b < mn / a) : (b > 0 ? a < mn / b : a < mx / b)) return true;
    *out = a * b; return false;
#endif
}

// Shortest round-trip formatting; integral values keep a trailing ".0" so Floats
// are always distinguishable from Ints in output.
// Shortest text that reads back as the same double. Like Python's repr: plain decimal
// notation when the decimal exponent is in [-4, 16), scientific otherwise; integral values
// keep a trailing ".0" so Floats are always recognisable.
inline std::string format_float(double v) {
    if (std::isnan(v)) return "nan";
    if (std::isinf(v)) return v > 0 ? "inf" : "-inf";
    if (v == 0) return std::signbit(v) ? "-0.0" : "0.0";
    char buf[64];
    for (int precision = 1; precision <= 17; ++precision) {
        std::snprintf(buf, sizeof buf, "%.*e", precision - 1, v);
        if (std::strtod(buf, nullptr) == v) break;
    }
    // buf is [-]d[.ddd]e[+-]XX
    std::string s = buf;
    const bool neg = s[0] == '-';
    if (neg) s.erase(0, 1);
    const auto epos = s.find('e');
    const int exp = std::atoi(s.c_str() + epos + 1);
    std::string digits;
    for (std::size_t i = 0; i < epos; ++i) if (s[i] != '.') digits.push_back(s[i]);
    while (digits.size() > 1 && digits.back() == '0') digits.pop_back();
    std::string out = neg ? "-" : "";
    if (exp >= -4 && exp < 16) {
        if (exp < 0) {
            out += "0." + std::string(static_cast<std::size_t>(-exp - 1), '0') + digits;
        } else if (static_cast<std::size_t>(exp) + 1 >= digits.size()) {
            out += digits + std::string(static_cast<std::size_t>(exp) + 1 - digits.size(), '0') + ".0";
        } else {
            out += digits.substr(0, static_cast<std::size_t>(exp) + 1) + "." + digits.substr(static_cast<std::size_t>(exp) + 1);
        }
        return out;
    }
    out += digits.substr(0, 1);
    if (digits.size() > 1) out += "." + digits.substr(1);
    char ebuf[16];
    std::snprintf(ebuf, sizeof ebuf, "e%c%02d", exp < 0 ? '-' : '+', exp < 0 ? -exp : exp);
    return out + ebuf;
}

inline std::string quote(const std::string& s) {
    std::string out = "\"";
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\t': out += "\\t"; break;
            case '\r': out += "\\r"; break;
            default: out.push_back(c);
        }
    }
    return out + "\"";
}

// Splits UTF-8 text into code points (invalid bytes become single-byte strings).
inline std::vector<std::string> utf8_chars(const std::string& s) {
    std::vector<std::string> out;
    std::size_t i = 0;
    while (i < s.size()) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        std::size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
        if (i + n > s.size()) n = 1;
        for (std::size_t k = 1; k < n; ++k)
            if ((static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80) { n = 1; break; }
        out.push_back(s.substr(i, n));
        i += n;
    }
    return out;
}

inline bool parse_int(const std::string& s, std::int64_t* out) {
    std::size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i;
    std::size_t end = s.size();
    while (end > i && (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\n' || s[end - 1] == '\r')) --end;
    if (i >= end) return false;
    bool neg = false;
    if (s[i] == '+' || s[i] == '-') { neg = s[i] == '-'; ++i; }
    if (i >= end) return false;
    std::int64_t v = 0;
    for (; i < end; ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
        const std::int64_t d = s[i] - '0';
        if (mul_overflow(v, 10, &v)) return false;
        if (neg ? sub_overflow(v, d, &v) : add_overflow(v, d, &v)) return false;
    }
    *out = v;
    return true;
}

inline bool parse_float(const std::string& s, double* out) {
    std::size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i;
    std::size_t end = s.size();
    while (end > i && (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\n' || s[end - 1] == '\r')) --end;
    if (i >= end) return false;
    const std::string t = s.substr(i, end - i);
    for (char c : t)
        if (!((c >= '0' && c <= '9') || c == '.' || c == 'e' || c == 'E' || c == '+' || c == '-')) return false;
    char* stop = nullptr;
    const double v = std::strtod(t.c_str(), &stop);
    if (stop != t.c_str() + t.size() || !std::isfinite(v)) return false;
    *out = v;
    return true;
}

inline std::string trim(const std::string& s) {
    std::size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\n' || s[a] == '\r')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\n' || s[b - 1] == '\r')) --b;
    return s.substr(a, b - a);
}

inline std::vector<std::string> split(const std::string& s, const std::string& sep) {
    std::vector<std::string> out;
    if (sep.empty()) return utf8_chars(s);
    std::size_t start = 0;
    while (true) {
        const auto pos = s.find(sep, start);
        if (pos == std::string::npos) { out.push_back(s.substr(start)); break; }
        out.push_back(s.substr(start, pos - start));
        start = pos + sep.size();
    }
    return out;
}

inline std::string replace_all(const std::string& s, const std::string& from, const std::string& to) {
    if (from.empty()) return s;
    std::string out;
    std::size_t start = 0;
    while (true) {
        const auto pos = s.find(from, start);
        if (pos == std::string::npos) { out += s.substr(start); break; }
        out += s.substr(start, pos - start);
        out += to;
        start = pos + from.size();
    }
    return out;
}

inline std::string ascii_case(std::string s, bool upper) {
    for (char& c : s) {
        if (upper && c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
        if (!upper && c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    }
    return s;
}

inline double round_half_away(double v) { return std::round(v); }

} // namespace kr
