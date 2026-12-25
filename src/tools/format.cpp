#include "tools/format.hpp"

#include "frontend/lexer.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <vector>

namespace kuro {
namespace {

bool is_open(Tok t) { return t == Tok::LParen || t == Tok::LBracket || t == Tok::LBrace; }
bool is_close(Tok t) { return t == Tok::RParen || t == Tok::RBracket || t == Tok::RBrace; }

bool is_keyword(Tok t) { return t >= Tok::Let && t <= Tok::Pub; }

// Tokens after which a `-` or `!` must be a prefix operator.
bool expects_operand(Tok t) {
    switch (t) {
        case Tok::LParen: case Tok::LBracket: case Tok::LBrace: case Tok::Comma: case Tok::Colon:
        case Tok::Semicolon: case Tok::Arrow: case Tok::FatArrow: case Tok::QuestionQuestion:
        case Tok::Plus: case Tok::Minus: case Tok::Star: case Tok::Slash: case Tok::Percent: case Tok::Bang: case Tok::Amp:
        case Tok::Eq: case Tok::EqEq: case Tok::BangEq: case Tok::Lt: case Tok::LtEq: case Tok::Gt: case Tok::GtEq:
        case Tok::PlusEq: case Tok::MinusEq: case Tok::StarEq: case Tok::SlashEq: case Tok::PercentEq:
        case Tok::Pipe: case Tok::Caret: case Tok::Tilde: case Tok::Shl:
        case Tok::AmpEq: case Tok::PipeEq: case Tok::CaretEq: case Tok::ShlEq:
        case Tok::DotDot: case Tok::DotDotEq:
            return true;
        default:
            // keywords like `return`, `in`, `and` are followed by an operand; `true`,
            // `false`, `null` and `self` are operands themselves
            return is_keyword(t) && t != Tok::True && t != Tok::False && t != Tok::Null && t != Tok::Self;
    }
}

// Tokens that end an operand, so a following `(` or `[` is a call or an index.
bool ends_operand(Tok t) {
    switch (t) {
        case Tok::Ident: case Tok::RParen: case Tok::RBracket: case Tok::String: case Tok::InterpString:
        case Tok::Question: case Tok::Self: case Tok::Fn:
            return true;
        default: return false;
    }
}

// Whether a space separates `prev` and `cur` on the same line. `prev_unary` tells whether
// `prev` was a prefix operator.
bool space_between(const Token& prev, const Token& cur, bool prev_unary) {
    const Tok p = prev.type, c = cur.type;
    if (c == Tok::Comment) return true;
    if (c == Tok::RParen || c == Tok::RBracket || c == Tok::Comma || c == Tok::Semicolon ||
        c == Tok::Dot || c == Tok::Question || c == Tok::Colon)
        return false;
    if (p == Tok::LParen || p == Tok::LBracket || p == Tok::Dot) return false;
    // `, .. }` in a struct pattern keeps its spaces; ranges `a..b` stay tight.
    if ((p == Tok::Comma || p == Tok::LBrace) && c == Tok::DotDot) return true;
    if (p == Tok::DotDot && c == Tok::RBrace) return true;
    if (p == Tok::DotDot || p == Tok::DotDotEq || c == Tok::DotDot || c == Tok::DotDotEq) return false;
    if (prev_unary) return false;
    // `>>` and `>>=` are written as two adjacent tokens; keep them together.
    if (p == Tok::Gt && (c == Tok::Gt || c == Tok::GtEq) && prev.span.line == cur.span.line &&
        prev.span.col + prev.span.len == cur.span.col)
        return false;
    if (c == Tok::LParen || c == Tok::LBracket) return !ends_operand(p);
    if (p == Tok::LBrace) return c != Tok::RBrace;
    return true;
}

struct Raw {
    std::vector<std::size_t> line_start;
    const std::string& src;
    explicit Raw(const std::string& s) : src(s) {
        line_start.push_back(0);
        for (std::size_t i = 0; i < s.size(); ++i)
            if (s[i] == '\n') line_start.push_back(i + 1);
    }
    std::size_t offset(const Span& sp) const {
        return line_start[static_cast<std::size_t>(sp.line - 1)] + static_cast<std::size_t>(sp.col - 1);
    }
    // Original spelling of a token (strings are stored decoded, so read them back).
    std::string text(const Token& t) const {
        if (t.type == Tok::Comment) {
            std::string s = t.text;
            while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.pop_back();
            return s;
        }
        if (t.type == Tok::String || t.type == Tok::InterpString)
            return src.substr(offset(t.span), static_cast<std::size_t>(t.span.len));
        return t.text;
    }
};

int end_line(const Token& t) {
    if (t.type != Tok::Comment) return t.span.line;
    return t.span.line + static_cast<int>(std::count(t.text.begin(), t.text.end(), '\n'));
}

std::vector<Token> lex_for_format(const std::string& src, std::string& error) {
    DiagnosticBag diags;
    LexOptions opt;
    opt.keep_comments = true;
    std::vector<Token> toks = lex(src, 0, diags, opt);
    if (diags.has_errors()) {
        const Diagnostic& d = diags.items().front();
        error = std::to_string(d.span.line) + ":" + std::to_string(d.span.col) + ": " + d.message;
    }
    return toks;
}

// Token sequence used for the safety check: kinds and spellings, without semicolons.
std::vector<std::pair<Tok, std::string>> signature(const std::vector<Token>& toks, const Raw& raw) {
    std::vector<std::pair<Tok, std::string>> out;
    for (auto& t : toks) {
        if (t.type == Tok::Semicolon || t.type == Tok::Eof) continue;
        out.emplace_back(t.type, raw.text(t));
    }
    return out;
}

// Marks the `<` and `>` tokens that delimit generic parameter or argument lists, so they are
// written tight (`Box<Int>`, `fn f<T>(x: T)`) instead of spaced like comparisons. Code
// tokens only; `toks` contains no implicit semicolons.
std::vector<bool> generic_brackets(const std::vector<Token>& toks) {
    std::vector<bool> gen(toks.size(), false);
    auto prev_code = [&](std::size_t i) -> std::ptrdiff_t {
        for (std::size_t k = i; k-- > 0;) if (toks[k].type != Tok::Comment) return static_cast<std::ptrdiff_t>(k);
        return -1;
    };
    for (std::size_t i = 0; i < toks.size(); ++i) {
        if (toks[i].type != Tok::Lt || gen[i]) continue;
        const std::ptrdiff_t n = prev_code(i);
        if (n < 0 || toks[static_cast<std::size_t>(n)].type != Tok::Ident) continue;
        const std::ptrdiff_t kw = prev_code(static_cast<std::size_t>(n));
        const bool decl = kw >= 0 && (toks[static_cast<std::size_t>(kw)].type == Tok::Fn || toks[static_cast<std::size_t>(kw)].type == Tok::Struct ||
                                      toks[static_cast<std::size_t>(kw)].type == Tok::Enum);
        const std::string& name = toks[static_cast<std::size_t>(n)].text;
        // A lowercase name is a call with explicit type arguments (`f<Int>(x)`) only in the
        // form the parser accepts: every argument starts like a type and '>' is followed by '('
        // or ends the expression.
        const bool call_form = !decl && (name.empty() || !std::isupper(static_cast<unsigned char>(name[0])));
        // find the matching '>' through tokens that can appear in a type
        int depth = 0;
        std::size_t close = 0;
        std::vector<std::size_t> inner;
        for (std::size_t k = i; k < toks.size(); ++k) {
            const Tok t = toks[k].type;
            if (t == Tok::Comment) continue;
            if (t == Tok::Lt) { ++depth; inner.push_back(k); continue; }
            if (t == Tok::Gt) { inner.push_back(k); if (--depth == 0) { close = k; break; } continue; }
            if (t == Tok::Ident || t == Tok::Comma || t == Tok::Colon || t == Tok::Plus || t == Tok::LBracket || t == Tok::RBracket ||
                t == Tok::Question || t == Tok::Fn || t == Tok::LParen || t == Tok::RParen || t == Tok::Arrow)
                continue;
            break;
        }
        if (close == 0) continue;
        if (call_form) {
            // ... or '>' ends the expression: a generic function as a value (`identity<Int>`).
            bool paren = close + 1 >= toks.size() || toks[close + 1].span.line > toks[close].span.line;
            if (!paren) {
                switch (toks[close + 1].type) {
                    case Tok::LParen: case Tok::RParen: case Tok::Comma: case Tok::RBracket: case Tok::RBrace: case Tok::Semicolon: paren = true; break;
                    default: break;
                }
            }
            bool typeish = paren;
            int d = 0;
            bool start = true;
            for (std::size_t k = i; typeish && k < close; ++k) {
                const Token& t = toks[k];
                if (t.type == Tok::Comment) continue;
                if (k > i && start) {
                    typeish = (t.type == Tok::Ident && !t.text.empty() && std::isupper(static_cast<unsigned char>(t.text[0]))) ||
                              t.type == Tok::LBracket || t.type == Tok::Fn;
                    start = false;
                }
                if (t.type == Tok::Lt || t.type == Tok::LParen || t.type == Tok::LBracket) { if (++d == 1) start = true; }
                else if (t.type == Tok::Gt || t.type == Tok::RParen || t.type == Tok::RBracket) --d;
                else if (t.type == Tok::Comma && d == 1) start = true;
            }
            if (typeish) for (std::size_t k : inner) gen[k] = true;
            continue;
        }
        bool ok = decl || close + 1 >= toks.size() || toks[close + 1].span.line > toks[close].span.line;
        if (!ok) {
            switch (toks[close + 1].type) {
                case Tok::Comma: case Tok::RParen: case Tok::LBrace: case Tok::Question: case Tok::RBracket: case Tok::Eq:
                case Tok::Semicolon: case Tok::Gt: case Tok::Arrow: case Tok::Where: case Tok::For: case Tok::Comment:
                case Tok::Dot: // `Tree<Int>.Leaf`, `Box<Int>.new(1)`
                    ok = true; break;
                default: break;
            }
        }
        if (ok) for (std::size_t k : inner) gen[k] = true;
    }
    return gen;
}

} // namespace

FormatResult format_source(const std::string& source) {
    FormatResult res;
    std::string err;
    std::vector<Token> all = lex_for_format(source, err);
    if (!err.empty()) { res.error = err; return res; }
    const Raw raw(source);

    // Only explicit tokens matter for layout; implicit semicolons come back from line breaks.
    // `ends[i]` records that a statement ends right after toks[i] (an implicit semicolon).
    std::vector<Token> toks;
    std::vector<bool> ends;
    for (auto& t : all) {
        if (t.type == Tok::Semicolon && t.implicit) {
            for (std::size_t k = toks.size(); k-- > 0;)
                if (toks[k].type != Tok::Comment) { ends[k] = true; break; }
            continue;
        }
        if (t.type == Tok::Eof) continue;
        toks.push_back(t);
        ends.push_back(t.type == Tok::Semicolon);
    }

    const std::vector<bool> generic = generic_brackets(toks);
    std::string out;
    struct Open { Tok type; int line; };
    std::vector<Open> stack;
    int out_line = 0;           // output line counter (for bracket bookkeeping)
    bool line_open = false;     // something has been written on the current output line
    const Token* prev = nullptr;
    const Token* prev_code = nullptr; // previous non-comment token
    bool prev_code_ends = false;      // a statement ended after prev_code
    bool prev_unary = false;
    bool prev_line_ended_open = false;
    bool pending_blank = false;

    for (std::size_t i = 0; i < toks.size(); ++i) {
        const Token& t = toks[i];
        // Explicit semicolons at the end of a line or before `}` are redundant.
        if (t.type == Tok::Semicolon) {
            const Token* next = i + 1 < toks.size() ? &toks[i + 1] : nullptr;
            const bool line_end = !next || next->span.line > t.span.line || next->type == Tok::Comment;
            if (line_end || next->type == Tok::RBrace) { prev_code_ends = true; continue; }
        }
        const bool new_line = !prev || t.span.line > end_line(*prev);
        if (new_line) {
            if (prev) {
                if (t.span.line - end_line(*prev) > 1) pending_blank = true;
                out += '\n';
                ++out_line;
            }
            // indentation: one level per output line that still has an open bracket,
            // after closing the brackets that begin this line
            std::size_t keep = stack.size();
            for (std::size_t k = i; k < toks.size() && is_close(toks[k].type) && toks[k].span.line == t.span.line && keep > 0; ++k)
                --keep;
            int levels = 0, last = -1;
            for (std::size_t k = 0; k < keep; ++k)
                if (stack[k].line != last && stack[k].line < out_line) { ++levels; last = stack[k].line; }
            // continuation line: the previous line ended mid-expression
            if (prev_code && t.type != Tok::Comment && !is_close(t.type)) {
                const Tok pt = prev_code->type;
                const bool ended_stmt = prev_code_ends || pt == Tok::LBrace || pt == Tok::LParen ||
                                        pt == Tok::LBracket || pt == Tok::Comma ||
                                        // a closing generic '>' ends a type or `identity<Int>`; no
                                        // implicit semicolon follows it
                                        (pt == Tok::Gt && generic[static_cast<std::size_t>(prev_code - toks.data())]);
                if (!ended_stmt) ++levels;
            }
            if (pending_blank && !prev_line_ended_open && !is_close(t.type)) out += '\n';
            pending_blank = false;
            out.append(static_cast<std::size_t>(levels) * 4, ' ');
            line_open = false;
        }
        bool space = line_open && prev && space_between(*prev, t, prev_unary);
        if (generic[i] || (i > 0 && prev == &toks[i - 1] && generic[i - 1] &&
                           (toks[i - 1].type == Tok::Lt || t.type == Tok::LParen)))
            space = false;
        if (line_open && space) out += ' ';
        out += raw.text(t);
        line_open = true;

        if (is_open(t.type)) stack.push_back({t.type, out_line});
        else if (is_close(t.type) && !stack.empty()) stack.pop_back();

        if (t.type != Tok::Comment) {
            prev_unary = t.type == Tok::Tilde || ((t.type == Tok::Amp || t.type == Tok::Minus || t.type == Tok::Bang) &&
                         (!prev_code || prev_code_ends || expects_operand(prev_code->type)));
            prev_code = &t;
            prev_code_ends = ends[i];
        }
        prev = &t;
        // a line that ends with an opening bracket suppresses a blank line right after it
        const Token* next = i + 1 < toks.size() ? &toks[i + 1] : nullptr;
        if (!next || next->span.line > end_line(t)) prev_line_ended_open = is_open(t.type);
    }
    if (!out.empty()) out += '\n';

    // Safety check: same tokens, and formatting is stable.
    std::string err2;
    std::vector<Token> again = lex_for_format(out, err2);
    if (!err2.empty() || signature(again, Raw(out)) != signature(all, raw)) {
        res.error = "internal formatter error: output would change the program's tokens" + (err2.empty() ? "" : " (" + err2 + ")");
        return res;
    }
    res.ok = true;
    res.output = std::move(out);
    return res;
}

} // namespace kuro
