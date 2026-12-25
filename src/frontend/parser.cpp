#include <cctype>
#include "frontend/parser.hpp"

#include <limits>
#include <unordered_map>

namespace kuro {

namespace {

struct ParseError {};

class Parser {
public:
    Parser(std::vector<Token> all, int file, DiagnosticBag& diags) : file_(file), diags_(diags) {
        std::string pending_doc;
        for (auto& t : all) {
            if (t.type == Tok::Comment) {
                if (t.text.rfind("///", 0) == 0) {
                    std::string line = t.text.substr(3);
                    if (!line.empty() && line[0] == ' ') line.erase(0, 1);
                    if (!pending_doc.empty()) pending_doc += "\n";
                    pending_doc += line;
                } else {
                    pending_doc.clear();
                }
                continue;
            }
            docs_.push_back(pending_doc);
            if (t.type != Tok::Semicolon) pending_doc.clear();
            toks_.push_back(std::move(t));
        }
    }

    std::unique_ptr<Module> module() {
        auto m = std::make_unique<Module>();
        m->file = file_;
        while (!check(Tok::Eof)) {
            if (match(Tok::Semicolon)) continue;
            const std::size_t before = pos_;
            try {
                top_level(*m);
            } catch (const ParseError&) {
                synchronize();
                if (pos_ == before) ++pos_; // always make progress (e.g. a stray '}')
            }
        }
        return m;
    }

    ExprP single_expression() {
        try {
            auto e = expression();
            while (match(Tok::Semicolon)) {}
            if (!check(Tok::Eof)) error(peek(), "unexpected tokens after expression");
            return e;
        } catch (const ParseError&) {
            return nullptr;
        }
    }

private:
    std::vector<Token> toks_;
    std::vector<std::string> docs_;
    std::size_t pos_ = 0;
    int file_;
    DiagnosticBag& diags_;
    bool no_struct_literal_ = false;
    // Statements produced by desugaring `let (a, b) = e`; the caller appends them right after
    // the statement it asked for.
    std::vector<StmtP> extra_stmts_;
    int hidden_ = 0; // counter for compiler-introduced variable names (not writable in source)
    struct RestoreFlag {
        bool& flag;
        bool value;
        ~RestoreFlag() { flag = value; }
    };

    const Token& peek(std::size_t ahead = 0) const {
        const std::size_t i = pos_ + ahead;
        return i < toks_.size() ? toks_[i] : toks_.back();
    }
    const Token& previous() const { return toks_[pos_ - 1]; }
    bool check(Tok t) const { return peek().type == t; }
    bool match(Tok t) { if (check(t)) { ++pos_; return true; } return false; }
    const Token& advance() { if (!check(Tok::Eof)) ++pos_; return previous(); }
    [[noreturn]] void error(const Token& at, const std::string& message, const std::string& help = {}) {
        Span s = at.span;
        if (at.type == Tok::Semicolon && at.implicit) s.len = 1;
        std::string msg = message;
        if (at.type == Tok::Semicolon && at.implicit) msg += " (found end of line)";
        else if (at.type == Tok::Eof) msg += " (found end of file)";
        else msg += " (found " + describe(at) + ")";
        diags_.error("parser", s, msg, help);
        throw ParseError{};
    }
    static std::string describe(const Token& t) {
        if (t.type == Tok::Ident) return "'" + t.text + "'";
        if (t.type == Tok::Int || t.type == Tok::Float) return "'" + t.text + "'";
        return tok_name(t.type);
    }
    const Token& expect(Tok t, const std::string& message, const std::string& help = {}) {
        if (check(t)) return advance();
        error(peek(), message, help);
    }
    void skip_implicit_semicolons() { while (check(Tok::Semicolon) && peek().implicit) ++pos_; }
    void skip_semicolons() { while (check(Tok::Semicolon)) ++pos_; }
    void end_statement() {
        if (match(Tok::Semicolon)) return;
        if (check(Tok::RBrace) || check(Tok::Eof)) return;
        // `>` closing generic arguments does not insert a semicolon at a line break
        if (pos_ > 0 && previous().type == Tok::Gt && peek().newline_before) return;
        error(peek(), "expected ';' or a line break after statement");
    }
    void synchronize() {
        int depth = 0;
        while (!check(Tok::Eof)) {
            const Tok t = peek().type;
            if (t == Tok::LBrace) ++depth;
            if (t == Tok::RBrace) { if (depth == 0) return; --depth; ++pos_; if (depth == 0) return; continue; }
            if (t == Tok::Semicolon && depth == 0) { ++pos_; return; }
            if (depth == 0 && (t == Tok::Fn || t == Tok::Struct || t == Tok::Enum || t == Tok::Impl || t == Tok::Trait ||
                               t == Tok::Let || t == Tok::Var || t == Tok::Const || t == Tok::Test) && pos_ > 0 &&
                previous().type == Tok::Semicolon)
                return;
            ++pos_;
        }
    }
    Span span_from(const Span& a, const Span& b) const {
        Span s = a;
        if (b.line == a.line && b.col + b.len > a.col) s.len = b.col + b.len - a.col;
        return s;
    }

    // ---------------------------------------------------------------- declarations
    void top_level(Module& m) {
        const std::string doc = docs_[pos_];
        if (match(Tok::Pub)) {
            diags_.warning("parser", previous().span, "'pub' is reserved; all declarations are currently visible to importers");
        }
        switch (peek().type) {
            case Tok::Import: {
                const Token& kw = advance();
                const Token& path = expect(Tok::String, "expected a string path after 'import'");
                ImportDecl d; d.path = path.text; d.span = span_from(kw.span, path.span);
                m.imports.push_back(d);
                end_statement();
                return;
            }
            case Tok::Fn:
                if (peek(1).type == Tok::Ident) { advance(); m.functions.push_back(function(doc, false)); return; }
                break;
            case Tok::Struct: advance(); m.structs.push_back(struct_decl(doc)); return;
            case Tok::Enum: advance(); m.enums.push_back(enum_decl(doc)); return;
            case Tok::Impl: advance(); m.impls.push_back(impl_decl()); return;
            case Tok::Trait: advance(); m.traits.push_back(trait_decl(doc)); return;
            case Tok::Const: {
                advance();
                auto c = std::make_unique<ConstDecl>();
                const Token& name = expect(Tok::Ident, "expected a constant name after 'const'");
                c->name = name.text; c->name_span = name.span; c->doc = doc;
                if (match(Tok::Colon)) c->type = type();
                expect(Tok::Eq, "expected '=' in constant declaration");
                c->value = expression();
                end_statement();
                m.consts.push_back(std::move(c));
                return;
            }
            case Tok::Test: {
                const Token& kw = advance();
                auto t = std::make_unique<TestDecl>();
                const Token& name = expect(Tok::String, "expected a test name string after 'test'");
                t->name = name.text; t->span = span_from(kw.span, name.span);
                t->body = block();
                skip_semicolons();
                m.tests.push_back(std::move(t));
                return;
            }
            default: break;
        }
        m.statements.push_back(statement());
        for (auto& x : extra_stmts_) m.statements.push_back(std::move(x));
        extra_stmts_.clear();
    }

    std::unique_ptr<FnDecl> function(const std::string& doc, bool allow_self, bool signature_only = false) {
        auto f = std::make_unique<FnDecl>();
        f->span = previous().span;
        const Token& name = expect(Tok::Ident, "expected a function name after 'fn'");
        f->name = name.text; f->name_span = name.span; f->doc = doc;
        if (check(Tok::Lt)) f->type_params = type_params();
        parameters(*f, allow_self);
        if (match(Tok::Arrow)) f->ret = type();
        if (signature_only && !check(Tok::LBrace)) {
            f->has_body = false;
            end_statement();
            skip_semicolons();
            return f;
        }
        f->body = block();
        skip_semicolons();
        return f;
    }

    // `<T, U: Ord + Show>`
    std::vector<GenericParam> type_params() {
        std::vector<GenericParam> out;
        expect(Tok::Lt, "expected '<'");
        if (!check(Tok::Gt)) {
            do {
                if (check(Tok::Gt)) break;
                out.push_back(generic_param("expected a type parameter name"));
            } while (match(Tok::Comma));
        }
        expect(Tok::Gt, "expected '>' after type parameters");
        return out;
    }
    GenericParam generic_param(const char* what) {
        GenericParam g;
        const Token& name = expect(Tok::Ident, what);
        g.name = name.text; g.span = name.span;
        if (match(Tok::Colon)) {
            do {
                const Token& b = expect(Tok::Ident, "expected a trait name in the bound");
                g.bounds.push_back(b.text); g.bound_spans.push_back(b.span);
            } while (match(Tok::Plus));
        }
        return g;
    }

    void parameters(FnDecl& f, bool allow_self, bool is_lambda = false) {
        expect(Tok::LParen, "expected '(' after function name");
        if (!check(Tok::RParen)) {
            do {
                if (check(Tok::RParen)) break; // trailing comma
                if (check(Tok::Self) || (check(Tok::Var) && peek(1).type == Tok::Self)) {
                    const bool mut = match(Tok::Var);
                    const Token& s = advance();
                    if (!allow_self || !f.params.empty() || f.has_self)
                        diags_.error("parser", s.span, "'self' is only allowed as the first parameter of a method in an 'impl' block");
                    f.has_self = true; f.self_mutable = mut;
                    continue;
                }
                Param p;
                if (check(Tok::Var)) {
                    const Span v = advance().span;
                    if (is_lambda) diags_.error("parser", v, "closure parameters cannot be 'var'", "pass the value in and return the result instead");
                    else p.is_var = true;
                }
                const Token& name = expect(Tok::Ident, "expected a parameter name");
                p.name = name.text; p.span = name.span;
                if (is_lambda && !check(Tok::Colon)) { f.params.push_back(std::move(p)); continue; }
                expect(Tok::Colon, "expected ':' and a type after parameter '" + name.text + "'",
                       "parameters need explicit types, for example: fn add(a: Int, b: Int) -> Int");
                p.type = type();
                f.params.push_back(std::move(p));
            } while (match(Tok::Comma));
        }
        expect(Tok::RParen, "expected ')' after parameters");
    }

    std::unique_ptr<StructDecl> struct_decl(const std::string& doc) {
        auto s = std::make_unique<StructDecl>();
        const Token& name = expect(Tok::Ident, "expected a struct name after 'struct'");
        s->name = name.text; s->name_span = name.span; s->doc = doc;
        if (check(Tok::Lt)) s->type_params = type_params();
        expect(Tok::LBrace, "expected '{' after struct name");
        skip_semicolons();
        while (!check(Tok::RBrace) && !check(Tok::Eof)) {
            FieldDecl f;
            f.doc = docs_[pos_];
            const Token& fname = expect(Tok::Ident, "expected a field name");
            f.name = fname.text; f.span = fname.span;
            expect(Tok::Colon, "expected ':' after field name");
            f.type = type();
            s->fields.push_back(std::move(f));
            const bool generic_end = previous().type == Tok::Gt && peek().newline_before && !check(Tok::RBrace);
            if (!match(Tok::Comma) && !match(Tok::Semicolon) && !generic_end) break;
            skip_semicolons();
        }
        skip_semicolons();
        expect(Tok::RBrace, "expected '}' after struct fields");
        skip_semicolons();
        return s;
    }

    std::unique_ptr<EnumDecl> enum_decl(const std::string& doc) {
        auto e = std::make_unique<EnumDecl>();
        const Token& name = expect(Tok::Ident, "expected an enum name after 'enum'");
        e->name = name.text; e->name_span = name.span; e->doc = doc;
        if (check(Tok::Lt)) e->type_params = type_params();
        expect(Tok::LBrace, "expected '{' after enum name");
        skip_semicolons();
        while (!check(Tok::RBrace) && !check(Tok::Eof)) {
            VariantDecl v;
            v.doc = docs_[pos_];
            const Token& vname = expect(Tok::Ident, "expected a variant name");
            v.name = vname.text; v.span = vname.span;
            if (match(Tok::LParen)) {
                if (!check(Tok::RParen)) {
                    do { v.payload.push_back(type()); } while (match(Tok::Comma));
                }
                expect(Tok::RParen, "expected ')' after variant payload types");
            }
            e->variants.push_back(std::move(v));
            if (!match(Tok::Comma) && !match(Tok::Semicolon)) break;
            skip_semicolons();
        }
        skip_semicolons();
        expect(Tok::RBrace, "expected '}' after enum variants");
        skip_semicolons();
        return e;
    }

    std::unique_ptr<ImplDecl> impl_decl() {
        auto d = std::make_unique<ImplDecl>();
        const Token& name = expect(Tok::Ident, "expected a type name after 'impl'");
        d->type_name = name.text; d->name_span = name.span;
        if (match(Tok::For)) {
            d->trait_name = d->type_name; d->trait_span = d->name_span;
            const Token& target = expect(Tok::Ident, "expected a type name after 'for'");
            d->type_name = target.text; d->name_span = target.span;
        }
        if (check(Tok::Lt))
            error(peek(), "type parameters of the implemented type are in scope automatically",
                  "write 'impl " + d->type_name + " { ... }' and use the struct's parameter names inside");
        if (match(Tok::Where)) {
            do { d->where_clauses.push_back(generic_param("expected a type parameter name in the 'where' clause")); }
            while (match(Tok::Comma));
        }
        expect(Tok::LBrace, "expected '{' after impl type name");
        skip_semicolons();
        while (!check(Tok::RBrace) && !check(Tok::Eof)) {
            const std::string doc = docs_[pos_];
            expect(Tok::Fn, "expected 'fn' inside an impl block");
            d->methods.push_back(function(doc, true));
            skip_semicolons();
        }
        expect(Tok::RBrace, "expected '}' after impl block");
        skip_semicolons();
        return d;
    }

    std::unique_ptr<TraitDecl> trait_decl(const std::string& doc) {
        auto d = std::make_unique<TraitDecl>();
        const Token& name = expect(Tok::Ident, "expected a trait name after 'trait'");
        d->name = name.text; d->name_span = name.span; d->doc = doc;
        if (match(Tok::Colon)) {
            do {
                const Token& b = expect(Tok::Ident, "expected a supertrait name after ':'");
                d->supers.push_back(b.text); d->super_spans.push_back(b.span);
            } while (match(Tok::Plus));
        }
        expect(Tok::LBrace, "expected '{' after trait name");
        skip_semicolons();
        while (!check(Tok::RBrace) && !check(Tok::Eof)) {
            const std::string mdoc = docs_[pos_];
            expect(Tok::Fn, "expected 'fn' inside a trait");
            d->methods.push_back(function(mdoc, true, true));
            skip_semicolons();
        }
        expect(Tok::RBrace, "expected '}' after trait body");
        skip_semicolons();
        return d;
    }

    // ---------------------------------------------------------------- types
    static constexpr std::size_t kMaxTuple = 8;
    bool previous_was_not_comma(const Token& close) const {
        return pos_ >= 2 && toks_[pos_ - 2].type != Tok::Comma && &close == &toks_[pos_ - 1];
    }
    TypeExprP type() {
        auto t = std::make_unique<TypeExpr>();
        const Token& start = peek();
        t->span = start.span;
        if (match(Tok::LBracket)) {
            auto first = type();
            if (match(Tok::Colon)) {
                t->kind = TypeExpr::Kind::Map;
                t->args.push_back(std::move(first));
                t->args.push_back(type());
            } else {
                t->kind = TypeExpr::Kind::Array;
                t->args.push_back(std::move(first));
            }
            const Token& close = expect(Tok::RBracket, "expected ']' to close the type");
            t->span = span_from(start.span, close.span);
        } else if (match(Tok::LParen)) {
            // `(A)` is A; `(A, B, ...)` is a tuple type.
            std::vector<TypeExprP> elems;
            do {
                if (check(Tok::RParen)) break;
                elems.push_back(type());
            } while (match(Tok::Comma));
            const Token& close = expect(Tok::RParen, "expected ')' to close the type");
            if (elems.size() == 1 && previous_was_not_comma(close)) {
                t = std::move(elems[0]);
            } else {
                if (elems.size() < 2 || elems.size() > kMaxTuple)
                    error(start, "a tuple type has 2 to " + std::to_string(kMaxTuple) + " elements");
                t->name = "#Tuple" + std::to_string(elems.size());
                t->args = std::move(elems);
                t->span = span_from(start.span, close.span);
            }
        } else if (match(Tok::Fn)) {
            t->kind = TypeExpr::Kind::Fn;
            expect(Tok::LParen, "expected '(' in function type");
            if (!check(Tok::RParen)) {
                do { t->args.push_back(type()); } while (match(Tok::Comma));
            }
            expect(Tok::RParen, "expected ')' in function type");
            if (match(Tok::Arrow)) t->args.push_back(type());
            else {
                auto v = std::make_unique<TypeExpr>(); v->name = "Void"; v->span = previous().span;
                t->args.push_back(std::move(v));
            }
        } else {
            const Token& name = expect(Tok::Ident, "expected a type");
            t->name = name.text;
            t->span = name.span;
            if (match(Tok::Lt)) {
                do { t->args.push_back(type()); } while (match(Tok::Comma));
                const Token& close = expect(Tok::Gt, "expected '>' to close the type arguments");
                t->span = span_from(name.span, close.span);
            }
        }
        while (check(Tok::Question)) {
            const Token& q = advance();
            auto opt = std::make_unique<TypeExpr>();
            opt->kind = TypeExpr::Kind::Optional;
            opt->span = span_from(t->span, q.span);
            opt->args.push_back(std::move(t));
            t = std::move(opt);
        }
        return t;
    }

    // ---------------------------------------------------------------- statements
    Block block() {
        Block b;
        b.open = expect(Tok::LBrace, "expected '{' to start a block").span;
        skip_semicolons();
        while (!check(Tok::RBrace) && !check(Tok::Eof)) {
            try {
                b.stmts.push_back(statement());
                for (auto& x : extra_stmts_) b.stmts.push_back(std::move(x));
                extra_stmts_.clear();
            } catch (const ParseError&) {
                extra_stmts_.clear();
                synchronize();
            }
            skip_semicolons();
        }
        b.close = expect(Tok::RBrace, "expected '}' to close the block").span;
        return b;
    }

    Block condition_block() {
        if (!check(Tok::LBrace))
            error(peek(), "expected '{' after condition",
                  "conditions are followed by a braced block: if ready { ... }");
        return block();
    }

    ExprP condition() {
        const bool saved = no_struct_literal_;
        const RestoreFlag restore_saved{no_struct_literal_, saved}; // also restored when a parse error unwinds
        no_struct_literal_ = true;
        auto e = expression();
        no_struct_literal_ = saved;
        return e;
    }

    // Lowers an irrefutable tuple pattern bound to `src` into one `let` per name.
    void destructure(const Pattern& p, const std::string& src, const Span& src_span, bool mut, const Span& span,
                     std::vector<StmtP>& out) {
        if (p.kind != Pattern::Kind::Tuple && p.kind != Pattern::Kind::Struct) {
            diags_.error("parser", p.span, "only names, '_', tuple and struct patterns can be destructured here", "use 'match' for patterns that can fail");
            return;
        }
        for (std::size_t i = 0; i < p.subpatterns.size(); ++i) {
            const Pattern& sp = *p.subpatterns[i];
            if (sp.kind == Pattern::Kind::Wildcard) continue;
            auto base = make(Expr::Kind::Ident, src_span); base->text = src;
            auto f = make(Expr::Kind::Field, sp.span);
            f->text = p.kind == Pattern::Kind::Struct ? p.field_names[i] : "_" + std::to_string(i);
            f->left = std::move(base);
            auto s = std::make_unique<Stmt>();
            s->kind = Stmt::Kind::Let; s->span = span; s->mutable_binding = mut; s->expr = std::move(f);
            if (sp.kind == Pattern::Kind::Binding) {
                s->name = sp.name; s->name_span = sp.span;
                out.push_back(std::move(s));
            } else {
                s->name = "_$" + std::to_string(hidden_++); s->name_span = sp.span;
                const std::string inner = s->name;
                out.push_back(std::move(s));
                destructure(sp, inner, sp.span, mut, span, out);
            }
        }
    }
    StmtP statement() {
        auto s = std::make_unique<Stmt>();
        const Token& start = peek();
        s->span = start.span;
        switch (start.type) {
            case Tok::Let: case Tok::Var: {
                advance();
                s->kind = Stmt::Kind::Let;
                s->mutable_binding = start.type == Tok::Var;
                if (check(Tok::LParen) || (check(Tok::Ident) && peek(1).type == Tok::LBrace)) {
                    // `let (a, b) = e` (or `let Point { x, y } = e`) binds a hidden temporary, then each name from its elements.
                    auto pat = single_pattern();
                    s->name = "_$" + std::to_string(hidden_++); s->name_span = pat->span;
                    if (match(Tok::Colon)) s->declared_type = type();
                    expect(Tok::Eq, "expected '=' after the pattern");
                    s->expr = expression();
                    end_statement();
                    std::vector<StmtP> out;
                    destructure(*pat, s->name, s->name_span, s->mutable_binding, s->span, out);
                    for (auto& x : out) extra_stmts_.push_back(std::move(x));
                    s->shape = std::move(pat);
                    return s;
                }
                const Token& name = expect(Tok::Ident, std::string("expected a variable name after ") + tok_name(start.type));
                s->name = name.text; s->name_span = name.span;
                if (match(Tok::Colon)) s->declared_type = type();
                expect(Tok::Eq, "expected '=' after variable name", "variables must be initialized: let count = 0");
                s->expr = expression();
                end_statement();
                return s;
            }
            case Tok::If: return if_statement();
            case Tok::While: {
                advance();
                if (match(Tok::Let)) {
                    s->kind = Stmt::Kind::WhileLet;
                    let_target(*s, "while let");
                } else {
                    s->kind = Stmt::Kind::While;
                }
                s->expr = condition();
                s->body = condition_block();
                match(Tok::Semicolon);
                return s;
            }
            case Tok::For: {
                advance();
                s->kind = Stmt::Kind::For;
                PatternP pat;
                if (check(Tok::LParen) || (check(Tok::Ident) && peek(1).type == Tok::LBrace)) {
                    pat = single_pattern();
                    s->name = "_$" + std::to_string(hidden_++); s->name_span = pat->span;
                } else {
                    const Token& name = expect(Tok::Ident, "expected a loop variable after 'for'");
                    s->name = name.text; s->name_span = name.span;
                }
                expect(Tok::In, "expected 'in' after the loop variable");
                const bool saved = no_struct_literal_;
                const RestoreFlag restore_saved{no_struct_literal_, saved}; // also restored when a parse error unwinds
                no_struct_literal_ = true;
                s->expr = expression();
                if (match(Tok::DotDot) || match(Tok::DotDotEq)) {
                    s->range_inclusive = previous().type == Tok::DotDotEq;
                    s->range_end = expression();
                }
                no_struct_literal_ = saved;
                s->body = condition_block();
                if (pat) {
                    std::vector<StmtP> lets;
                    destructure(*pat, s->name, s->name_span, false, pat->span, lets);
                    s->body.stmts.insert(s->body.stmts.begin(), std::make_move_iterator(lets.begin()), std::make_move_iterator(lets.end()));
                    s->shape = std::move(pat);
                }
                match(Tok::Semicolon);
                return s;
            }
            case Tok::Return: {
                advance();
                s->kind = Stmt::Kind::Return;
                if (!check(Tok::Semicolon) && !check(Tok::RBrace) && !check(Tok::Eof)) s->expr = expression();
                end_statement();
                return s;
            }
            case Tok::Break: advance(); s->kind = Stmt::Kind::Break; end_statement(); return s;
            case Tok::Continue: advance(); s->kind = Stmt::Kind::Continue; end_statement(); return s;
            case Tok::LBrace: {
                s->kind = Stmt::Kind::Block;
                s->body = block();
                match(Tok::Semicolon);
                return s;
            }
            case Tok::Fn:
                if (peek(1).type == Tok::Ident) {
                    error(peek(), "nested named functions are not supported",
                          "declare it at the top level, or use a closure: let f = fn(x: Int) -> Int { return x }");
                }
                break;
            default: break;
        }
        auto e = expression();
        static const std::unordered_map<Tok, std::string> assign_ops = {
            {Tok::Eq, "="}, {Tok::PlusEq, "+="}, {Tok::MinusEq, "-="}, {Tok::StarEq, "*="},
            {Tok::SlashEq, "/="}, {Tok::PercentEq, "%="}, {Tok::AmpEq, "&="}, {Tok::PipeEq, "|="},
            {Tok::CaretEq, "^="}, {Tok::ShlEq, "<<="}};
        const auto it = assign_ops.find(peek().type);
        const bool shr_assign = shr_assign_ahead();
        if (it != assign_ops.end() || shr_assign) {
            advance();
            if (shr_assign) advance();
            s->kind = Stmt::Kind::Assign;
            s->assign_op = shr_assign ? ">>=" : it->second;
            s->target = std::move(e);
            s->expr = expression();
            end_statement();
            return s;
        }
        s->kind = Stmt::Kind::Expr;
        s->expr = std::move(e);
        if (s->expr->kind == Expr::Kind::Match) { match(Tok::Semicolon); return s; }
        end_statement();
        return s;
    }

    // `if let name =` unwraps an optional; any other pattern (`if let Ok(v) =`) is tested
    // against the value and kept in `shape`.
    void let_target(Stmt& s, const std::string& form) {
        auto pat = pattern();
        if (pat->kind == Pattern::Kind::Binding) {
            s.name = pat->name; s.name_span = pat->span;
            expect(Tok::Eq, "expected '=' after '" + form + " " + s.name + "'");
            return;
        }
        s.name_span = pat->span;
        s.shape = std::move(pat);
        expect(Tok::Eq, "expected '=' after the pattern in '" + form + "'", form + " name = optional_value, or " + form + " Pattern(x) = value");
    }

    StmtP if_statement() {
        auto s = std::make_unique<Stmt>();
        const Token& kw = advance();
        s->span = kw.span;
        if (match(Tok::Let)) {
            s->kind = Stmt::Kind::IfLet;
            let_target(*s, "if let");
            s->expr = condition();
        } else {
            s->kind = Stmt::Kind::If;
            s->expr = condition();
        }
        s->body = condition_block();
        // Allow `else` on the line after the closing brace.
        if (check(Tok::Semicolon) && peek().implicit && peek(1).type == Tok::Else) ++pos_;
        if (match(Tok::Else)) {
            if (check(Tok::If)) {
                s->else_if = if_statement();
                return s;
            }
            s->else_block = std::make_unique<Block>(block());
        }
        match(Tok::Semicolon);
        return s;
    }

    // ---------------------------------------------------------------- expressions
    ExprP make(Expr::Kind kind, const Span& span) {
        auto e = std::make_unique<Expr>();
        e->kind = kind; e->span = span;
        return e;
    }

    ExprP expression() { return logical_or(); }

    ExprP logical_or() {
        auto e = logical_and();
        while (check(Tok::Or)) {
            const Token& op = advance();
            auto r = make(Expr::Kind::Logical, op.span);
            r->op = "or"; r->left = std::move(e); r->right = logical_and();
            e = std::move(r);
        }
        return e;
    }
    ExprP logical_and() {
        auto e = equality();
        while (check(Tok::And)) {
            const Token& op = advance();
            auto r = make(Expr::Kind::Logical, op.span);
            r->op = "and"; r->left = std::move(e); r->right = equality();
            e = std::move(r);
        }
        return e;
    }
    ExprP equality() {
        auto e = comparison();
        while (check(Tok::EqEq) || check(Tok::BangEq)) {
            const Token& op = advance();
            auto r = make(Expr::Kind::Binary, op.span);
            r->op = op.text; r->left = std::move(e); r->right = comparison();
            e = std::move(r);
        }
        return e;
    }
    // `>>` and `>>=` are two adjacent tokens rather than one, so that nested generic argument
    // lists such as `Box<Box<Int>>` close without splitting a token.
    bool adjacent(std::size_t k) const {
        const Token& a = peek(k);
        const Token& b = peek(k + 1);
        return a.span.line == b.span.line && a.span.col + a.span.len == b.span.col;
    }
    bool shr_ahead() const { return check(Tok::Gt) && peek(1).type == Tok::Gt && adjacent(0); }
    bool shr_assign_ahead() const { return check(Tok::Gt) && peek(1).type == Tok::GtEq && adjacent(0); }
    ExprP comparison() {
        auto e = coalesce();
        while ((check(Tok::Lt) || check(Tok::LtEq) || check(Tok::Gt) || check(Tok::GtEq)) && !shr_assign_ahead()) {
            const Token& op = advance();
            auto r = make(Expr::Kind::Binary, op.span);
            r->op = op.text; r->left = std::move(e); r->right = coalesce();
            e = std::move(r);
        }
        return e;
    }
    ExprP coalesce() {
        auto e = bit_or();
        if (check(Tok::QuestionQuestion)) {
            const Token& op = advance();
            auto r = make(Expr::Kind::Coalesce, op.span);
            r->op = "??"; r->left = std::move(e); r->right = coalesce();
            return r;
        }
        return e;
    }
    // Bitwise operators bind tighter than comparisons (unlike C), so `x & 1 == 0` means
    // `(x & 1) == 0`. From loosest: `|`, `^`, `&`, then the shifts `<<` and `>>`.
    ExprP binary_left(ExprP (Parser::*next)(), std::initializer_list<Tok> ops) {
        auto e = (this->*next)();
        for (;;) {
            bool hit = false;
            for (Tok t : ops) hit = hit || check(t);
            if (!hit) break;
            const Token& op = advance();
            auto r = make(Expr::Kind::Binary, op.span);
            r->op = op.text; r->left = std::move(e); r->right = (this->*next)();
            e = std::move(r);
        }
        return e;
    }
    ExprP bit_or() { return binary_left(&Parser::bit_xor, {Tok::Pipe}); }
    ExprP bit_xor() { return binary_left(&Parser::bit_and, {Tok::Caret}); }
    ExprP bit_and() { return binary_left(&Parser::shift, {Tok::Amp}); }
    ExprP shift() {
        auto e = additive();
        while (check(Tok::Shl) || shr_ahead()) {
            const Token& op = advance();
            Span sp = op.span;
            std::string text = op.text;
            if (op.type == Tok::Gt) { advance(); sp.len = 2; text = ">>"; }
            auto r = make(Expr::Kind::Binary, sp);
            r->op = text; r->left = std::move(e); r->right = additive();
            e = std::move(r);
        }
        return e;
    }
    ExprP additive() {
        auto e = multiplicative();
        while (check(Tok::Plus) || check(Tok::Minus)) {
            const Token& op = advance();
            auto r = make(Expr::Kind::Binary, op.span);
            r->op = op.text; r->left = std::move(e); r->right = multiplicative();
            e = std::move(r);
        }
        return e;
    }
    ExprP multiplicative() {
        auto e = unary();
        while (check(Tok::Star) || check(Tok::Slash) || check(Tok::Percent)) {
            const Token& op = advance();
            auto r = make(Expr::Kind::Binary, op.span);
            r->op = op.text; r->left = std::move(e); r->right = unary();
            e = std::move(r);
        }
        return e;
    }
    ExprP unary() {
        // The magnitude 2^63 cannot be represented by a positive Int, but its negative
        // is exactly INT64_MIN. Consume that one token pair as a signed literal.
        if (check(Tok::Minus) && peek(1).type == Tok::IntMinMagnitude) {
            const Token& minus = advance();
            const Token& magnitude = advance();
            auto value = make(Expr::Kind::Int, span_from(minus.span, magnitude.span));
            value->int_value = std::numeric_limits<std::int64_t>::min();
            return value;
        }
        if (check(Tok::Bang) || check(Tok::Minus) || check(Tok::Tilde)) {
            const Token& op = advance();
            auto r = make(Expr::Kind::Unary, op.span);
            r->op = op.text; r->right = unary();
            return r;
        }
        return postfix();
    }

    std::vector<ExprP> call_args() {
        std::vector<ExprP> args;
        const bool saved = no_struct_literal_;
        const RestoreFlag restore_saved{no_struct_literal_, saved}; // also restored when a parse error unwinds
        no_struct_literal_ = false;
        if (!check(Tok::RParen)) {
            do {
                if (check(Tok::RParen)) break;
                if (check(Tok::Amp)) {
                    const Span amp = advance().span;
                    ExprP a = expression();
                    a->by_ref = true; a->ref_span = amp;
                    args.push_back(std::move(a));
                    continue;
                }
                args.push_back(expression());
            } while (match(Tok::Comma));
        }
        no_struct_literal_ = saved;
        expect(Tok::RParen, "expected ')' after arguments");
        return args;
    }

    // At a '<' after a name: is this an explicit type argument list (`f<Int>(x)`, `xs.m<[T]>(y)`)
    // rather than a comparison? It is when the tokens up to the matching '>' can form types,
    // every argument starts like a type (a capitalized name, '[' or 'fn'), and '>' is directly
    // followed by '(' on the same line. `a < B, C > (d)` therefore reads as type arguments; write
    // the comparisons with lowercase names or parentheses.
    // With `after_type`, '>' may also be followed by '.' and a name: `Tree<Int>.Leaf`,
    // `Box<Int>.new(1)` (nothing else can follow a comparison's '>' with a '.').
    bool type_args_ahead(bool after_type = false) const {
        if (!check(Tok::Lt)) return false;
        int angle = 0, paren = 0;
        bool arg_start = true;
        for (std::size_t k = 0;; ++k) {
            const Token& t = peek(k);
            if (k > 0 && t.newline_before && paren == 0) return false;
            if (arg_start && k > 0) {
                const bool typeish = (t.type == Tok::Ident && !t.text.empty() && std::isupper(static_cast<unsigned char>(t.text[0]))) ||
                                     t.type == Tok::LBracket || t.type == Tok::Fn;
                if (!typeish) return false;
                arg_start = false;
            }
            switch (t.type) {
                case Tok::Lt: ++angle; if (angle == 1) arg_start = true; break;
                case Tok::Gt:
                    if (--angle == 0) {
                        const Token& n = peek(k + 1);
                        if (after_type && n.type == Tok::Dot && !n.newline_before && peek(k + 2).type == Tok::Ident) return true;
                        if (n.type == Tok::LParen && !n.newline_before) return true;
                        // A generic function as a value, `identity<Int>`: '>' ends the expression.
                        if (!after_type) {
                            switch (n.type) {
                                case Tok::RParen: case Tok::Comma: case Tok::RBracket: case Tok::RBrace: case Tok::Semicolon: case Tok::Eof: return true;
                                default: return n.newline_before;
                            }
                        }
                        return false;
                    }
                    break;
                case Tok::Comma: if (angle == 1 && paren == 0) arg_start = true; break;
                case Tok::LParen: ++paren; break;
                case Tok::RParen: if (--paren < 0) return false; break;
                case Tok::Ident: case Tok::Colon: case Tok::LBracket: case Tok::RBracket: case Tok::Question: case Tok::Fn: case Tok::Arrow: break;
                default: return false;
            }
        }
    }
    std::vector<TypeExprP> type_arg_list() {
        std::vector<TypeExprP> out;
        expect(Tok::Lt, "expected '<'");
        do { out.push_back(type()); } while (match(Tok::Comma));
        expect(Tok::Gt, "expected '>' to close the type arguments");
        return out;
    }

    ExprP postfix() {
        auto e = primary();
        while (true) {
            if (e->kind == Expr::Kind::Ident && e->type_args.empty() &&
                type_args_ahead(!e->text.empty() && std::isupper(static_cast<unsigned char>(e->text[0])))) {
                e->type_args = type_arg_list();
                continue;
            }
            if (check(Tok::LParen)) {
                const Token& open = advance();
                auto call = make(Expr::Kind::Call, e->span);
                (void)open;
                call->args = call_args();
                call->left = std::move(e);
                e = std::move(call);
            } else if (check(Tok::Dot) && (peek(1).type == Tok::Int || peek(1).type == Tok::Float)) {
                // Tuple elements: `t.0`; `t.0.1` lexes its indices as the Float `0.1`.
                advance();
                const Token& idx = advance();
                std::vector<std::string> parts;
                std::string text = idx.text;
                if (idx.type == Tok::Float) {
                    const auto dot = text.find('.');
                    if (dot == std::string::npos || text.find_first_not_of("0123456789.") != std::string::npos)
                        error(idx, "expected a tuple element index after '.'");
                    parts = {text.substr(0, dot), text.substr(dot + 1)};
                } else {
                    if (text.find_first_not_of("0123456789") != std::string::npos) error(idx, "expected a tuple element index after '.'");
                    parts = {text};
                }
                for (auto& part : parts) {
                    auto f = make(Expr::Kind::Field, idx.span);
                    f->text = "_" + std::to_string(std::stoll(part.size() > 9 ? std::string("999999999") : part));
                    f->left = std::move(e);
                    e = std::move(f);
                }
            } else if (check(Tok::Dot)) {
                advance();
                const Token& name = expect(Tok::Ident, "expected a field or method name after '.'");
                std::vector<TypeExprP> targs;
                if (type_args_ahead()) targs = type_arg_list();
                if (check(Tok::LParen)) {
                    advance();
                    auto m = make(Expr::Kind::MethodCall, name.span);
                    m->text = name.text;
                    m->type_args = std::move(targs);
                    m->left = std::move(e);
                    m->args = call_args();
                    e = std::move(m);
                } else {
                    auto f = make(Expr::Kind::Field, name.span);
                    f->text = name.text;
                    f->left = std::move(e);
                    e = std::move(f);
                }
            } else if (check(Tok::LBracket)) {
                const Token& open = advance();
                auto idx = make(Expr::Kind::Index, open.span);
                const bool saved = no_struct_literal_;
                const RestoreFlag restore_saved{no_struct_literal_, saved}; // also restored when a parse error unwinds
                no_struct_literal_ = false;
                idx->left = std::move(e);
                idx->right = expression();
                no_struct_literal_ = saved;
                expect(Tok::RBracket, "expected ']' after index");
                e = std::move(idx);
            } else if (check(Tok::Question)) {
                const Token& q = advance();
                auto t = make(Expr::Kind::Try, q.span);
                t->left = std::move(e);
                e = std::move(t);
            } else {
                return e;
            }
        }
    }

    bool looks_like_struct_literal() const {
        if (no_struct_literal_ || peek().type != Tok::LBrace) return false;
        std::size_t i = 1;
        while (peek(i).type == Tok::Semicolon && peek(i).implicit) ++i;
        if (peek(i).type == Tok::RBrace) return true;
        return peek(i).type == Tok::Ident && peek(i + 1).type == Tok::Colon;
    }

    ExprP primary() {
        const Token& t = peek();
        switch (t.type) {
            case Tok::Int: { advance(); auto e = make(Expr::Kind::Int, t.span); e->int_value = t.int_value; return e; }
            case Tok::IntMinMagnitude:
                error(t, "integer literal magnitude 9223372036854775808 requires a leading '-'",
                      "the minimum representable Int is -9223372036854775808");
            case Tok::Float: { advance(); auto e = make(Expr::Kind::Float, t.span); e->float_value = t.float_value; return e; }
            case Tok::String: { advance(); auto e = make(Expr::Kind::String, t.span); e->text = t.text; return e; }
            case Tok::InterpString: { advance(); return interpolation(t); }
            case Tok::True: case Tok::False: {
                advance(); auto e = make(Expr::Kind::Bool, t.span); e->bool_value = t.type == Tok::True; return e;
            }
            case Tok::Null: { advance(); return make(Expr::Kind::Null, t.span); }
            case Tok::Self: { advance(); auto e = make(Expr::Kind::Ident, t.span); e->text = "self"; return e; }
            case Tok::Ident: {
                advance();
                if (looks_like_struct_literal()) return struct_literal(t);
                auto e = make(Expr::Kind::Ident, t.span); e->text = t.text; return e;
            }
            case Tok::LParen: {
                advance();
                const bool saved = no_struct_literal_;
                const RestoreFlag restore_saved{no_struct_literal_, saved}; // also restored when a parse error unwinds
                no_struct_literal_ = false;
                auto e = expression();
                if (check(Tok::Comma)) {
                    // A tuple: lowered to a literal of the built-in struct `#TupleN { _0: ..., _1: ... }`.
                    auto tup = make(Expr::Kind::StructLit, t.span);
                    tup->field_spans.push_back(e->span);
                    tup->args.push_back(std::move(e));
                    while (match(Tok::Comma)) {
                        if (check(Tok::RParen)) break;
                        tup->field_spans.push_back(peek().span);
                        tup->args.push_back(expression());
                    }
                    const Token& close = expect(Tok::RParen, "expected ')' to close the tuple");
                    if (tup->args.size() > kMaxTuple) error(t, "a tuple has at most " + std::to_string(kMaxTuple) + " elements");
                    for (std::size_t i = 0; i < tup->args.size(); ++i) tup->field_names.push_back("_" + std::to_string(i));
                    tup->text = "#Tuple" + std::to_string(tup->args.size());
                    tup->span = span_from(t.span, close.span);
                    no_struct_literal_ = saved;
                    return tup;
                }
                no_struct_literal_ = saved;
                expect(Tok::RParen, "expected ')' after expression");
                return e;
            }
            case Tok::LBracket: return collection_literal();
            case Tok::Fn: return lambda();
            case Tok::Match: return match_expression();
            case Tok::If: return if_expression();
            default: break;
        }
        error(t, "expected an expression");
    }

    ExprP interpolation(const Token& t) {
        auto e = make(Expr::Kind::Interp, t.span);
        for (const auto& part : t.parts) {
            if (!part.is_expr) {
                if (part.text.empty()) continue;
                auto s = make(Expr::Kind::String, t.span); s->text = part.text;
                e->args.push_back(std::move(s));
            } else {
                auto inner = parse_expression_source(part.text, file_, part.line, part.col, diags_);
                if (!inner) throw ParseError{};
                e->args.push_back(std::move(inner));
            }
        }
        return e;
    }

    ExprP struct_literal(const Token& name) {
        auto e = make(Expr::Kind::StructLit, name.span);
        e->text = name.text;
        expect(Tok::LBrace, "expected '{'");
        skip_implicit_semicolons();
        const bool saved = no_struct_literal_;
        const RestoreFlag restore_saved{no_struct_literal_, saved}; // also restored when a parse error unwinds
        no_struct_literal_ = false;
        while (!check(Tok::RBrace) && !check(Tok::Eof)) {
            const Token& field = expect(Tok::Ident, "expected a field name in struct literal");
            expect(Tok::Colon, "expected ':' after field name");
            e->field_names.push_back(field.text);
            e->field_spans.push_back(field.span);
            e->args.push_back(expression());
            skip_implicit_semicolons();
            if (!match(Tok::Comma)) break;
            skip_implicit_semicolons();
        }
        no_struct_literal_ = saved;
        skip_implicit_semicolons();
        expect(Tok::RBrace, "expected '}' to close the struct literal");
        return e;
    }

    ExprP collection_literal() {
        const Token& open = advance();
        // [:] is the empty map literal.
        if (check(Tok::Colon) && peek(1).type == Tok::RBracket) {
            advance(); advance();
            return make(Expr::Kind::Map, open.span);
        }
        const bool saved = no_struct_literal_;
        const RestoreFlag restore_saved{no_struct_literal_, saved}; // also restored when a parse error unwinds
        no_struct_literal_ = false;
        auto e = make(Expr::Kind::Array, open.span);
        if (!check(Tok::RBracket)) {
            auto first = expression();
            if (match(Tok::Colon)) {
                e->kind = Expr::Kind::Map;
                e->args.push_back(std::move(first));
                e->args.push_back(expression());
                while (match(Tok::Comma)) {
                    if (check(Tok::RBracket)) break;
                    e->args.push_back(expression());
                    expect(Tok::Colon, "expected ':' between map key and value");
                    e->args.push_back(expression());
                }
            } else {
                e->args.push_back(std::move(first));
                while (match(Tok::Comma)) {
                    if (check(Tok::RBracket)) break;
                    e->args.push_back(expression());
                }
            }
        }
        no_struct_literal_ = saved;
        expect(Tok::RBracket, "expected ']' to close the literal");
        return e;
    }

    ExprP lambda() {
        const Token& kw = advance();
        auto e = make(Expr::Kind::Lambda, kw.span);
        auto f = std::make_unique<FnDecl>();
        f->name = "<closure>"; f->span = kw.span; f->name_span = kw.span;
        parameters(*f, false, true);
        if (match(Tok::Arrow)) f->ret = type();
        const bool saved = no_struct_literal_;
        const RestoreFlag restore_saved{no_struct_literal_, saved}; // also restored when a parse error unwinds
        no_struct_literal_ = false;
        if (check(Tok::FatArrow)) {
            const Token& arrow = advance();
            auto ret = std::make_unique<Stmt>();
            ret->kind = Stmt::Kind::Return; ret->span = arrow.span;
            ret->expr = expression();
            f->body.open = arrow.span; f->body.close = previous().span;
            f->body.stmts.push_back(std::move(ret));
        } else {
            f->body = block();
        }
        no_struct_literal_ = saved;
        e->lambda = std::move(f);
        return e;
    }

    // pattern = single_pattern { "|" single_pattern }
    PatternP pattern() {
        auto first = single_pattern();
        if (!check(Tok::Pipe)) return first;
        auto p = std::make_unique<Pattern>();
        p->kind = Pattern::Kind::Or;
        p->span = first->span;
        p->subpatterns.push_back(std::move(first));
        while (match(Tok::Pipe)) p->subpatterns.push_back(single_pattern());
        const Span& last = p->subpatterns.back()->span;
        if (last.line == p->span.line && last.col >= p->span.col) p->span.len = last.col + last.len - p->span.col;
        return p;
    }
    bool int_literal_ahead(std::size_t k) const {
        return peek(k).type == Tok::Int ||
               (peek(k).type == Tok::Minus && (peek(k + 1).type == Tok::Int || peek(k + 1).type == Tok::IntMinMagnitude));
    }
    std::int64_t int_literal() {
        const bool neg = match(Tok::Minus);
        const Token& v = advance();
        return v.type == Tok::IntMinMagnitude ? std::numeric_limits<std::int64_t>::min() : neg ? -v.int_value : v.int_value;
    }
    PatternP single_pattern() {
        auto p = std::make_unique<Pattern>();
        const Token& t = peek();
        p->span = t.span;
        if (t.type == Tok::Ident && t.text == "_") { advance(); p->kind = Pattern::Kind::Wildcard; return p; }
        if (int_literal_ahead(0)) {
            p->kind = Pattern::Kind::Int;
            p->int_value = int_literal();
            if (check(Tok::DotDot) || check(Tok::DotDotEq)) {
                p->range_inclusive = advance().type == Tok::DotDotEq;
                if (!int_literal_ahead(0)) error(peek(), "expected an integer after '..' in a range pattern");
                p->kind = Pattern::Kind::Range;
                p->range_hi = int_literal();
                const Span& end = previous().span;
                if (end.line == p->span.line) p->span.len = end.col + end.len - p->span.col;
            }
            return p;
        }
        if (t.type == Tok::String) { advance(); p->kind = Pattern::Kind::String; p->string_value = t.text; return p; }
        if (t.type == Tok::True || t.type == Tok::False) {
            advance(); p->kind = Pattern::Kind::Bool; p->bool_value = t.type == Tok::True; return p;
        }
        if (t.type == Tok::Null) { advance(); p->kind = Pattern::Kind::Null; return p; }
        if (t.type == Tok::LParen) {
            advance();
            auto first = pattern();
            if (match(Tok::RParen)) return first; // a parenthesized pattern
            expect(Tok::Comma, "expected ',' or ')' in a tuple pattern");
            p->kind = Pattern::Kind::Tuple;
            p->subpatterns.push_back(std::move(first));
            while (!check(Tok::RParen)) {
                p->subpatterns.push_back(pattern());
                if (!match(Tok::Comma)) break;
            }
            const Token& close = expect(Tok::RParen, "expected ')' to close the tuple pattern");
            if (close.span.line == p->span.line) p->span.len = close.span.col + close.span.len - p->span.col;
            return p;
        }
        if (t.type == Tok::Ident) {
            advance();
            std::string name = t.text;
            if (match(Tok::Dot)) {
                const Token& v = expect(Tok::Ident, "expected a variant name after '.'");
                p->enum_name = name; name = v.text; p->span = v.span;
                p->kind = Pattern::Kind::Variant;
            }
            p->name = name;
            if (p->kind != Pattern::Kind::Variant && check(Tok::LBrace)) {
                // `Point { x, y: 0, .. }`
                advance();
                p->kind = Pattern::Kind::Struct;
                skip_semicolons();
                while (!check(Tok::RBrace)) {
                    if (match(Tok::DotDot)) { p->has_rest = true; skip_semicolons(); break; }
                    const Token& f = expect(Tok::Ident, "expected a field name in the struct pattern");
                    p->field_names.push_back(f.text);
                    if (match(Tok::Colon)) {
                        p->subpatterns.push_back(pattern());
                    } else {
                        auto b = std::make_unique<Pattern>();
                        b->kind = Pattern::Kind::Binding; b->name = f.text; b->span = f.span;
                        p->subpatterns.push_back(std::move(b));
                    }
                    skip_semicolons();
                    if (!match(Tok::Comma)) break;
                    skip_semicolons();
                }
                const Token& close = expect(Tok::RBrace, "expected '}' to close the struct pattern", "write the fields as Point { x, y: 0, .. }");
                if (close.span.line == p->span.line) p->span.len = close.span.col + close.span.len - p->span.col;
                return p;
            }
            if (match(Tok::LParen)) {
                p->kind = Pattern::Kind::Variant;
                if (!check(Tok::RParen)) {
                    do { p->subpatterns.push_back(pattern()); } while (match(Tok::Comma));
                }
                expect(Tok::RParen, "expected ')' after variant patterns");
            } else if (p->kind != Pattern::Kind::Variant) {
                // A bare name is a binding unless the checker resolves it to a unit variant.
                p->kind = Pattern::Kind::Binding;
            }
            return p;
        }
        error(t, "expected a pattern");
    }

    ExprP match_expression() {
        const Token& kw = advance();
        auto e = make(Expr::Kind::Match, kw.span);
        e->left = condition();
        expect(Tok::LBrace, "expected '{' after match subject");
        skip_semicolons();
        const bool saved = no_struct_literal_;
        const RestoreFlag restore_saved{no_struct_literal_, saved}; // also restored when a parse error unwinds
        no_struct_literal_ = false;
        while (!check(Tok::RBrace) && !check(Tok::Eof)) {
            MatchArm arm;
            arm.span = peek().span;
            arm.pattern = pattern();
            if (match(Tok::If)) arm.guard = expression();
            expect(Tok::FatArrow, "expected '=>' after match pattern");
            if (check(Tok::LBrace) && !looks_like_struct_literal_after_brace()) {
                arm.block = std::make_unique<Block>(block());
            } else {
                arm.expr = expression();
            }
            e->arms.push_back(std::move(arm));
            const bool line_break = check(Tok::Semicolon);
            skip_implicit_semicolons();
            if (!line_break && !match(Tok::Comma) && !match(Tok::Semicolon) && !check(Tok::RBrace))
                error(peek(), "expected ',' or a line break between match arms");
            if (line_break) match(Tok::Comma);
            skip_semicolons();
        }
        no_struct_literal_ = saved;
        expect(Tok::RBrace, "expected '}' to close the match");
        return e;
    }
    bool looks_like_struct_literal_after_brace() const { return false; }

    // `if cond { a } else { b }` used as a value. An `else` is required; `else if` nests another
    // if expression as the only statement of the else block.
    ExprP if_expression() {
        const Token& kw = advance();
        auto e = make(Expr::Kind::If, kw.span);
        if (check(Tok::Let))
            error(peek(), "'if let' cannot be used as a value", "use a match: match x { null => a, v => b }");
        e->left = condition();
        const bool saved = no_struct_literal_;
        const RestoreFlag restore_saved{no_struct_literal_, saved};
        no_struct_literal_ = false;
        e->then_block = std::make_unique<Block>(condition_block());
        if (check(Tok::Semicolon) && peek().implicit && peek(1).type == Tok::Else) ++pos_;
        if (!match(Tok::Else))
            error(peek(), "an 'if' used as a value needs an 'else' branch",
                  "add one: if ready { 1 } else { 0 }");
        if (check(Tok::If)) {
            auto nested = if_expression();
            Block b;
            b.open = nested->span;
            b.close = nested->span;
            auto s = std::make_unique<Stmt>();
            s->kind = Stmt::Kind::Expr;
            s->span = nested->span;
            s->expr = std::move(nested);
            b.stmts.push_back(std::move(s));
            e->else_block = std::make_unique<Block>(std::move(b));
        } else {
            e->else_block = std::make_unique<Block>(block());
        }
        return e;
    }
};

} // namespace

std::unique_ptr<Module> parse_module(const std::string& source, int file, DiagnosticBag& diags) {
    LexOptions opt; opt.keep_comments = true;
    auto tokens = lex(source, file, diags, opt);
    Parser parser(std::move(tokens), file, diags);
    return parser.module();
}

ExprP parse_expression_source(const std::string& source, int file, int line, int col, DiagnosticBag& diags) {
    LexOptions opt; opt.line_offset = line; opt.col_offset = col;
    auto tokens = lex(source, file, diags, opt);
    Parser parser(std::move(tokens), file, diags);
    return parser.single_expression();
}

} // namespace kuro
