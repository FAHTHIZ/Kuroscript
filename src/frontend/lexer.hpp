// Tokenizer with Go-style automatic semicolon insertion.
#pragma once

#include "support/diag.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace kuro {

enum class Tok {
    // punctuation
    LParen, RParen, LBrace, RBrace, LBracket, RBracket, Comma, Dot, DotDot, DotDotEq,
    Colon, Semicolon, Arrow, FatArrow, Question, QuestionQuestion,
    Plus, Minus, Star, Slash, Percent, Bang, Amp, Pipe, Caret, Tilde, Shl,
    Eq, EqEq, BangEq, Lt, LtEq, Gt, GtEq,
    PlusEq, MinusEq, StarEq, SlashEq, PercentEq, AmpEq, PipeEq, CaretEq, ShlEq,
    // literals
    Ident, Int, IntMinMagnitude, Float, String, InterpString,
    // keywords
    Let, Var, Const, Fn, Return, If, Else, While, For, In, Break, Continue,
    Struct, Enum, Impl, Match, True, False, Null, And, Or, Self, Import, Test, Trait, Where, Pub,
    // trivia (only produced when comments are requested)
    Comment,
    Eof
};

const char* tok_name(Tok t);

struct InterpPart {
    bool is_expr = false;
    std::string text;  // literal text, or the expression source
    int line = 0;      // start position of the expression source
    int col = 0;
};

struct Token {
    Tok type = Tok::Eof;
    std::string text;            // raw lexeme (or decoded string value for String)
    std::int64_t int_value = 0;
    double float_value = 0;
    std::vector<InterpPart> parts;
    Span span;
    bool implicit = false;       // semicolon inserted at a line break
    bool newline_before = false; // first token on its line (used by the formatter)
    int blank_lines_before = 0;  // number of empty lines before this token
};

struct LexOptions {
    bool keep_comments = false;
    int line_offset = 0;  // used for sub-lexing interpolated expressions
    int col_offset = 0;
};

std::vector<Token> lex(const std::string& source, int file, DiagnosticBag& diags, LexOptions options = {});

} // namespace kuro
