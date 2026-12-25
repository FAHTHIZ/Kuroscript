#include "frontend/lexer.hpp"

#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <unordered_map>

namespace kuro {

const char* tok_name(Tok t) {
    switch (t) {
        case Tok::LParen: return "'('"; case Tok::RParen: return "')'";
        case Tok::LBrace: return "'{'"; case Tok::RBrace: return "'}'";
        case Tok::LBracket: return "'['"; case Tok::RBracket: return "']'";
        case Tok::Comma: return "','"; case Tok::Dot: return "'.'";
        case Tok::DotDot: return "'..'"; case Tok::DotDotEq: return "'..='";
        case Tok::Colon: return "':'"; case Tok::Semicolon: return "';'";
        case Tok::Arrow: return "'->'"; case Tok::FatArrow: return "'=>'";
        case Tok::Question: return "'?'"; case Tok::QuestionQuestion: return "'?""?'";
        case Tok::Plus: return "'+'"; case Tok::Minus: return "'-'"; case Tok::Star: return "'*'";
        case Tok::Slash: return "'/'"; case Tok::Percent: return "'%'"; case Tok::Bang: return "'!'"; case Tok::Amp: return "'&'";
        case Tok::Pipe: return "'|'"; case Tok::Caret: return "'^'"; case Tok::Tilde: return "'~'"; case Tok::Shl: return "'<<'";
        case Tok::AmpEq: return "'&='"; case Tok::PipeEq: return "'|='"; case Tok::CaretEq: return "'^='"; case Tok::ShlEq: return "'<<='";
        case Tok::Eq: return "'='"; case Tok::EqEq: return "'=='"; case Tok::BangEq: return "'!='";
        case Tok::Lt: return "'<'"; case Tok::LtEq: return "'<='"; case Tok::Gt: return "'>'"; case Tok::GtEq: return "'>='";
        case Tok::PlusEq: return "'+='"; case Tok::MinusEq: return "'-='"; case Tok::StarEq: return "'*='";
        case Tok::SlashEq: return "'/='"; case Tok::PercentEq: return "'%='";
        case Tok::Ident: return "identifier"; case Tok::Int: return "integer literal";
        case Tok::IntMinMagnitude: return "the minimum Int magnitude";
        case Tok::Float: return "float literal"; case Tok::String: case Tok::InterpString: return "string literal";
        case Tok::Let: return "'let'"; case Tok::Var: return "'var'"; case Tok::Const: return "'const'";
        case Tok::Fn: return "'fn'"; case Tok::Return: return "'return'"; case Tok::If: return "'if'";
        case Tok::Else: return "'else'"; case Tok::While: return "'while'"; case Tok::For: return "'for'";
        case Tok::In: return "'in'"; case Tok::Break: return "'break'"; case Tok::Continue: return "'continue'";
        case Tok::Struct: return "'struct'"; case Tok::Enum: return "'enum'"; case Tok::Impl: return "'impl'";
        case Tok::Match: return "'match'"; case Tok::True: return "'true'"; case Tok::False: return "'false'";
        case Tok::Null: return "'null'"; case Tok::And: return "'and'"; case Tok::Or: return "'or'";
        case Tok::Self: return "'self'"; case Tok::Import: return "'import'"; case Tok::Test: return "'test'";
        case Tok::Trait: return "'trait'"; case Tok::Where: return "'where'"; case Tok::Pub: return "'pub'"; case Tok::Comment: return "comment"; case Tok::Eof: return "end of file";
    }
    return "token";
}

namespace {

class Lexer {
public:
    Lexer(const std::string& src, int file, DiagnosticBag& diags, LexOptions opt)
        : src_(src), file_(file), diags_(diags), opt_(opt) {}

    std::vector<Token> run() {
        while (true) {
            skip_space_and_comments();
            if (at_end()) break;
            start_ = pos_; start_line_ = line_; start_col_ = col_;
            scan();
        }
        insert_semicolon_if_needed();
        Token eof; eof.type = Tok::Eof; eof.span = span_at(line_, col_, 0);
        eof.newline_before = true; eof.blank_lines_before = blank_lines_;
        out_.push_back(eof);
        return std::move(out_);
    }

private:
    const std::string& src_;
    int file_;
    DiagnosticBag& diags_;
    LexOptions opt_;
    std::vector<Token> out_;
    std::size_t pos_ = 0, start_ = 0;
    int line_ = 1, col_ = 1, start_line_ = 1, start_col_ = 1;
    std::vector<char> delims_;
    bool line_start_ = true;
    int blank_lines_ = 0;

    Span span_at(int line, int col, int len) const {
        Span s; s.file = file_;
        if (opt_.line_offset > 0) {
            s.line = opt_.line_offset + line - 1;
            s.col = line == 1 ? opt_.col_offset + col - 1 : col;
        } else { s.line = line; s.col = col; }
        s.len = len;
        return s;
    }
    bool at_end() const { return pos_ >= src_.size(); }
    char peek(std::size_t ahead = 0) const { return pos_ + ahead < src_.size() ? src_[pos_ + ahead] : '\0'; }
    char advance() {
        const char c = src_[pos_++];
        if (c == '\n') { ++line_; col_ = 1; } else { ++col_; }
        return c;
    }
    bool match(char c) { if (peek() == c) { advance(); return true; } return false; }
    void error(const std::string& message, int len = 1) {
        diags_.error("lexer", span_at(start_line_, start_col_, len), message);
    }

    static bool ends_statement(Tok t) {
        switch (t) {
            case Tok::Ident: case Tok::Int: case Tok::IntMinMagnitude: case Tok::Float: case Tok::String: case Tok::InterpString:
            case Tok::True: case Tok::False: case Tok::Null: case Tok::Self:
            case Tok::Return: case Tok::Break: case Tok::Continue:
            case Tok::RParen: case Tok::RBracket: case Tok::RBrace: case Tok::Question:
                return true;
            default: return false;
        }
    }
    const Token* last_code_token() const {
        for (auto it = out_.rbegin(); it != out_.rend(); ++it)
            if (it->type != Tok::Comment) return &*it;
        return nullptr;
    }
    void insert_semicolon_if_needed() {
        const Token* last = last_code_token();
        if (!last || !ends_statement(last->type)) return;
        if (!delims_.empty() && delims_.back() != '{') return;
        Token semi; semi.type = Tok::Semicolon; semi.text = ";"; semi.implicit = true;
        semi.span = last->span; semi.span.col += last->span.len; semi.span.len = 1;
        out_.push_back(semi);
    }
    // Look past whitespace on following lines: a line starting with '.' continues a method chain.
    bool next_line_continues() const {
        std::size_t p = pos_;
        while (p < src_.size()) {
            const char c = src_[p];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { ++p; continue; }
            if (c == '/' && p + 1 < src_.size() && src_[p + 1] == '/') {
                while (p < src_.size() && src_[p] != '\n') ++p;
                continue;
            }
            return c == '.' && !(p + 1 < src_.size() && src_[p + 1] == '.');
        }
        return false;
    }

    void skip_space_and_comments() {
        while (!at_end()) {
            const char c = peek();
            if (c == '\n') {
                advance();
                if (!line_start_ && !next_line_continues()) insert_semicolon_if_needed();
                if (line_start_) ++blank_lines_;
                line_start_ = true;
            } else if (c == ' ' || c == '\t' || c == '\r') {
                advance();
            } else if (c == '/' && peek(1) == '/') {
                start_ = pos_; start_line_ = line_; start_col_ = col_;
                while (!at_end() && peek() != '\n') advance();
                if (opt_.keep_comments) {
                    Token t; t.type = Tok::Comment; t.text = src_.substr(start_, pos_ - start_);
                    t.span = span_at(start_line_, start_col_, static_cast<int>(pos_ - start_));
                    t.newline_before = line_start_; t.blank_lines_before = blank_lines_;
                    out_.push_back(std::move(t));
                }
                // A trailing comment must not suppress semicolon insertion on this line.
                if (!line_start_) {
                    // handled when the newline is consumed: line_start_ remains false
                } else {
                    blank_lines_ = 0;
                }
                if (line_start_) line_start_ = true;
            } else if (c == '/' && peek(1) == '*') {
                start_ = pos_; start_line_ = line_; start_col_ = col_;
                advance(); advance();
                int depth = 1;
                while (!at_end() && depth > 0) {
                    if (peek() == '/' && peek(1) == '*') { advance(); advance(); ++depth; }
                    else if (peek() == '*' && peek(1) == '/') { advance(); advance(); --depth; }
                    else advance();
                }
                if (depth > 0) error("unterminated block comment", 2);
                if (opt_.keep_comments) {
                    Token t; t.type = Tok::Comment; t.text = src_.substr(start_, pos_ - start_);
                    t.span = span_at(start_line_, start_col_, 2);
                    t.newline_before = line_start_; t.blank_lines_before = blank_lines_;
                    out_.push_back(std::move(t));
                }
            } else {
                break;
            }
        }
    }

    void add(Tok type) {
        Token t; t.type = type; t.text = src_.substr(start_, pos_ - start_);
        t.span = span_at(start_line_, start_col_, static_cast<int>(pos_ - start_));
        push(std::move(t));
    }
    void push(Token t) {
        t.newline_before = line_start_;
        t.blank_lines_before = line_start_ ? (blank_lines_ > 0 ? blank_lines_ - 1 : 0) : 0;
        if (line_start_ && !out_.empty()) t.blank_lines_before = blank_lines_ > 0 ? blank_lines_ - 1 : 0;
        line_start_ = false; blank_lines_ = 0;
        out_.push_back(std::move(t));
    }

    void open(char d, Tok t) { delims_.push_back(d); add(t); }
    void close(char d, Tok t) {
        if (!delims_.empty() && delims_.back() == d) delims_.pop_back();
        add(t);
    }

    void scan() {
        const char c = advance();
        switch (c) {
            case '(': open('(', Tok::LParen); return;
            case ')': close('(', Tok::RParen); return;
            case '{': open('{', Tok::LBrace); return;
            case '}': {
                // A closing brace ends the last statement in a block even without a newline.
                const Token* last = last_code_token();
                if (last && ends_statement(last->type) && last->type != Tok::Semicolon) {
                    Token semi; semi.type = Tok::Semicolon; semi.text = ";"; semi.implicit = true;
                    semi.span = span_at(start_line_, start_col_, 1);
                    out_.push_back(semi);
                }
                close('{', Tok::RBrace); return;
            }
            case '[': open('[', Tok::LBracket); return;
            case ']': close('[', Tok::RBracket); return;
            case ',': add(Tok::Comma); return;
            case ';': add(Tok::Semicolon); return;
            case ':': add(Tok::Colon); return;
            case '.':
                if (match('.')) { add(match('=') ? Tok::DotDotEq : Tok::DotDot); }
                else add(Tok::Dot);
                return;
            case '?': add(match('?') ? Tok::QuestionQuestion : Tok::Question); return;
            case '+': add(match('=') ? Tok::PlusEq : Tok::Plus); return;
            case '-':
                if (match('>')) add(Tok::Arrow);
                else add(match('=') ? Tok::MinusEq : Tok::Minus);
                return;
            case '*': add(match('=') ? Tok::StarEq : Tok::Star); return;
            case '/': add(match('=') ? Tok::SlashEq : Tok::Slash); return;
            case '%': add(match('=') ? Tok::PercentEq : Tok::Percent); return;
            case '!': add(match('=') ? Tok::BangEq : Tok::Bang); return;
            case '&': add(match('=') ? Tok::AmpEq : Tok::Amp); return;
            case '|': add(match('=') ? Tok::PipeEq : Tok::Pipe); return;
            case '^': add(match('=') ? Tok::CaretEq : Tok::Caret); return;
            case '~': add(Tok::Tilde); return;
            case '=':
                if (match('>')) add(Tok::FatArrow);
                else add(match('=') ? Tok::EqEq : Tok::Eq);
                return;
            case '<':
                if (match('<')) add(match('=') ? Tok::ShlEq : Tok::Shl);
                else add(match('=') ? Tok::LtEq : Tok::Lt);
                return;
            case '>': add(match('=') ? Tok::GtEq : Tok::Gt); return;
            case '"': string(); return;
            default: break;
        }
        if (std::isdigit(static_cast<unsigned char>(c))) { number(); return; }
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') { identifier(); return; }
        if (static_cast<unsigned char>(c) >= 0x80) {
            error("non-ASCII characters are only allowed inside strings and comments");
            while (!at_end() && (static_cast<unsigned char>(peek()) & 0xC0) == 0x80) advance();
            return;
        }
        error(std::string("unexpected character '") + c + "'");
    }

    void string() {
        std::string value;
        std::vector<InterpPart> parts;
        bool interpolated = false;
        while (!at_end() && peek() != '"') {
            if (peek() == '\n') { error("unterminated string (strings cannot span lines; use \\n)"); return; }
            const char c = advance();
            if (c == '\\') {
                if (at_end()) break;
                const char e = advance();
                switch (e) {
                    case 'n': value.push_back('\n'); break;
                    case 'r': value.push_back('\r'); break;
                    case 't': value.push_back('\t'); break;
                    case '0': value.push_back('\0'); break;
                    case '"': value.push_back('"'); break;
                    case '\\': value.push_back('\\'); break;
                    case '{': value.push_back('{'); break;
                    case '}': value.push_back('}'); break;
                    default:
                        diags_.error("lexer", span_at(line_, col_ - 2, 2),
                                     std::string("unsupported escape sequence '\\") + e + "'",
                                     "supported escapes: \\n \\r \\t \\0 \\\" \\\\ \\{ \\}");
                }
            } else if (c == '{') {
                interpolated = true;
                InterpPart lit; lit.text = value; parts.push_back(lit); value.clear();
                InterpPart expr; expr.is_expr = true;
                const Span here = span_at(line_, col_, 0);
                expr.line = here.line; expr.col = here.col;
                int depth = 1;
                while (!at_end() && peek() != '\n') {
                    if (peek() == '{') ++depth;
                    if (peek() == '}' && --depth == 0) break;
                    if (peek() == '"') {
                        // a nested string literal: copy it whole so its braces do not count
                        expr.text.push_back(advance());
                        while (!at_end() && peek() != '\n' && peek() != '"') {
                            if (peek() == '\\') expr.text.push_back(advance());
                            if (!at_end() && peek() != '\n') expr.text.push_back(advance());
                        }
                        if (at_end() || peek() != '"') { error("unterminated string inside interpolation"); return; }
                    }
                    expr.text.push_back(advance());
                }
                if (at_end() || peek() != '}') { error("unterminated interpolation; expected '}'"); return; }
                advance();
                if (expr.text.find_first_not_of(" \t") == std::string::npos) error("empty interpolation '{}'");
                parts.push_back(expr);
            } else {
                value.push_back(c);
            }
        }
        if (at_end()) { error("unterminated string"); return; }
        advance();
        Token t;
        t.span = span_at(start_line_, start_col_, static_cast<int>(pos_ - start_));
        if (interpolated) {
            InterpPart lit; lit.text = value; parts.push_back(lit);
            t.type = Tok::InterpString; t.parts = std::move(parts);
            t.text = src_.substr(start_, pos_ - start_);
        } else {
            t.type = Tok::String; t.text = std::move(value);
        }
        push(std::move(t));
    }

    void number() {
        const char first = src_[start_];
        if (first == '0' && (peek() == 'x' || peek() == 'b' || peek() == 'o')) {
            const char kind = advance();
            const int base = kind == 'x' ? 16 : kind == 'b' ? 2 : 8;
            std::string digits;
            while (std::isalnum(static_cast<unsigned char>(peek())) || peek() == '_') {
                const char d = advance();
                if (d != '_') digits.push_back(d);
            }
            errno = 0;
            char* end = nullptr;
            const unsigned long long v = digits.empty() ? 0 : std::strtoull(digits.c_str(), &end, base);
            if (digits.empty() || *end != '\0') { error("invalid integer literal", static_cast<int>(pos_ - start_)); return; }
            constexpr unsigned long long min_magnitude = 1ULL << 63;
            if (errno == ERANGE || v > min_magnitude) {
                error("integer literal does not fit in Int (64-bit signed)", static_cast<int>(pos_ - start_)); return;
            }
            Token t;
            if (v == min_magnitude) {
                // The unsigned magnitude is representable only as the operand of unary '-'.
                t.type = Tok::IntMinMagnitude;
                t.int_value = std::numeric_limits<std::int64_t>::min();
            } else {
                t.type = Tok::Int;
                t.int_value = static_cast<std::int64_t>(v);
            }
            t.text = src_.substr(start_, pos_ - start_);
            t.span = span_at(start_line_, start_col_, static_cast<int>(pos_ - start_));
            push(std::move(t));
            return;
        }
        bool is_float = false;
        while (std::isdigit(static_cast<unsigned char>(peek())) || peek() == '_') advance();
        if (peek() == '.' && std::isdigit(static_cast<unsigned char>(peek(1)))) {
            is_float = true; advance();
            while (std::isdigit(static_cast<unsigned char>(peek())) || peek() == '_') advance();
        }
        if (peek() == 'e' || peek() == 'E') {
            const char sign = peek(1);
            if (std::isdigit(static_cast<unsigned char>(sign)) ||
                ((sign == '+' || sign == '-') && std::isdigit(static_cast<unsigned char>(peek(2))))) {
                is_float = true; advance();
                if (peek() == '+' || peek() == '-') advance();
                while (std::isdigit(static_cast<unsigned char>(peek()))) advance();
            }
        }
        std::string text;
        for (std::size_t i = start_; i < pos_; ++i) if (src_[i] != '_') text.push_back(src_[i]);
        Token t; t.text = src_.substr(start_, pos_ - start_);
        t.span = span_at(start_line_, start_col_, static_cast<int>(pos_ - start_));
        errno = 0;
        if (is_float) {
            const double v = std::strtod(text.c_str(), nullptr);
            // underflow to a subnormal or zero is fine; only overflow is an error
            if (!std::isfinite(v)) { error("float literal is out of range", t.span.len); return; }
            t.type = Tok::Float; t.float_value = v;
        } else {
            const unsigned long long v = std::strtoull(text.c_str(), nullptr, 10);
            constexpr unsigned long long min_magnitude = 1ULL << 63;
            if (errno == ERANGE || v > min_magnitude) {
                error("integer literal does not fit in Int (64-bit signed)", t.span.len); return;
            }
            if (v == min_magnitude) {
                // The unsigned magnitude is representable only as the operand of unary '-'.
                t.type = Tok::IntMinMagnitude;
                t.int_value = std::numeric_limits<std::int64_t>::min();
            } else {
                t.type = Tok::Int;
                t.int_value = static_cast<std::int64_t>(v);
            }
        }
        push(std::move(t));
    }

    void identifier() {
        while (std::isalnum(static_cast<unsigned char>(peek())) || peek() == '_') advance();
        static const std::unordered_map<std::string, Tok> keywords = {
            {"let", Tok::Let}, {"var", Tok::Var}, {"const", Tok::Const}, {"fn", Tok::Fn},
            {"return", Tok::Return}, {"if", Tok::If}, {"else", Tok::Else}, {"while", Tok::While},
            {"for", Tok::For}, {"in", Tok::In}, {"break", Tok::Break}, {"continue", Tok::Continue},
            {"struct", Tok::Struct}, {"enum", Tok::Enum}, {"impl", Tok::Impl}, {"match", Tok::Match},
            {"true", Tok::True}, {"false", Tok::False}, {"null", Tok::Null}, {"and", Tok::And},
            {"or", Tok::Or}, {"self", Tok::Self}, {"import", Tok::Import}, {"test", Tok::Test},
            {"pub", Tok::Pub}, {"trait", Tok::Trait}, {"where", Tok::Where},
        };
        const auto text = src_.substr(start_, pos_ - start_);
        const auto it = keywords.find(text);
        add(it == keywords.end() ? Tok::Ident : it->second);
    }
};

} // namespace

std::vector<Token> lex(const std::string& source, int file, DiagnosticBag& diags, LexOptions options) {
    Lexer lexer(source, file, diags, options);
    return lexer.run();
}

} // namespace kuro
