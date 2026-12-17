#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace kuro {

using Value = std::variant<std::monostate, double, bool, std::string>;

class Error : public std::runtime_error {
public:
    Error(std::string phase, std::size_t line, std::size_t column, std::string message)
        : std::runtime_error(std::move(message)), phase_(std::move(phase)), line_(line), column_(column) {}
    const std::string& phase() const noexcept { return phase_; }
    std::size_t line() const noexcept { return line_; }
    std::size_t column() const noexcept { return column_; }
private:
    std::string phase_;
    std::size_t line_;
    std::size_t column_;
};

std::string value_type(const Value& value) {
    if (std::holds_alternative<std::monostate>(value)) return "Null";
    if (std::holds_alternative<double>(value)) return "Number";
    if (std::holds_alternative<bool>(value)) return "Bool";
    return "String";
}

std::string value_string(const Value& value) {
    if (std::holds_alternative<std::monostate>(value)) return "null";
    if (const auto* number = std::get_if<double>(&value)) {
        std::ostringstream out;
        out << std::setprecision(15) << *number;
        return out.str();
    }
    if (const auto* boolean = std::get_if<bool>(&value)) return *boolean ? "true" : "false";
    return std::get<std::string>(value);
}

enum class TokenType {
    LeftParen, RightParen, LeftBrace, RightBrace, Comma, Dot,
    Minus, Plus, Semicolon, Slash, Star,
    Bang, BangEqual, Equal, EqualEqual,
    Greater, GreaterEqual, Less, LessEqual,
    Identifier, String, Number,
    And, Or, Let, If, Else, While, True, False, Null,
    Eof
};

struct Token {
    TokenType type;
    std::string lexeme;
    Value literal{};
    std::size_t line = 1;
    std::size_t column = 1;
};

class Lexer {
public:
    explicit Lexer(const std::string& source) : source_(source) {}

    std::vector<Token> scan() {
        while (!at_end()) {
            start_ = current_;
            start_line_ = line_;
            start_column_ = column_;
            scan_token();
        }
        tokens_.push_back({TokenType::Eof, "", {}, line_, column_});
        return tokens_;
    }

private:
    const std::string& source_;
    std::vector<Token> tokens_;
    std::size_t start_ = 0;
    std::size_t current_ = 0;
    std::size_t line_ = 1;
    std::size_t column_ = 1;
    std::size_t start_line_ = 1;
    std::size_t start_column_ = 1;

    bool at_end() const { return current_ >= source_.size(); }
    char peek() const { return at_end() ? '\0' : source_[current_]; }
    char peek_next() const { return current_ + 1 >= source_.size() ? '\0' : source_[current_ + 1]; }
    char advance() {
        const char c = source_[current_++];
        if (c == '\n') { ++line_; column_ = 1; }
        else { ++column_; }
        return c;
    }
    bool match(char expected) {
        if (at_end() || source_[current_] != expected) return false;
        advance();
        return true;
    }
    void add(TokenType type) {
        tokens_.push_back({type, source_.substr(start_, current_ - start_), {}, start_line_, start_column_});
    }
    void add(TokenType type, Value value) {
        tokens_.push_back({type, source_.substr(start_, current_ - start_), std::move(value), start_line_, start_column_});
    }
    [[noreturn]] void fail(const std::string& message) const {
        throw Error("lexer", start_line_, start_column_, message);
    }
    static bool alpha(char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0 || c == '_'; }
    static bool digit(char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; }

    void scan_token() {
        const char c = advance();
        switch (c) {
            case '(': add(TokenType::LeftParen); break;
            case ')': add(TokenType::RightParen); break;
            case '{': add(TokenType::LeftBrace); break;
            case '}': add(TokenType::RightBrace); break;
            case ',': add(TokenType::Comma); break;
            case '.': add(TokenType::Dot); break;
            case '-': add(TokenType::Minus); break;
            case '+': add(TokenType::Plus); break;
            case ';': add(TokenType::Semicolon); break;
            case '*': add(TokenType::Star); break;
            case '!': add(match('=') ? TokenType::BangEqual : TokenType::Bang); break;
            case '=': add(match('=') ? TokenType::EqualEqual : TokenType::Equal); break;
            case '<': add(match('=') ? TokenType::LessEqual : TokenType::Less); break;
            case '>': add(match('=') ? TokenType::GreaterEqual : TokenType::Greater); break;
            case '/':
                if (match('/')) { while (peek() != '\n' && !at_end()) advance(); }
                else { add(TokenType::Slash); }
                break;
            case ' ': case '\r': case '\t': break;
            case '\n': break;
            case '"': string(); break;
            default:
                if (digit(c)) number();
                else if (alpha(c)) identifier();
                else fail(std::string("unexpected character '") + c + "'");
        }
    }

    void string() {
        std::string value;
        while (!at_end() && peek() != '"') {
            char c = advance();
            if (c == '\\') {
                if (at_end()) fail("unterminated escape sequence");
                const char escaped = advance();
                switch (escaped) {
                    case 'n': value.push_back('\n'); break;
                    case 'r': value.push_back('\r'); break;
                    case 't': value.push_back('\t'); break;
                    case '"': value.push_back('"'); break;
                    case '\\': value.push_back('\\'); break;
                    default: fail(std::string("unsupported escape sequence \\") + escaped + "'");
                }
            } else {
                value.push_back(c);
            }
        }
        if (at_end()) fail("unterminated string");
        advance();
        add(TokenType::String, std::move(value));
    }

    void number() {
        while (digit(peek())) advance();
        if (peek() == '.' && digit(peek_next())) {
            advance();
            while (digit(peek())) advance();
        }
        const std::string text = source_.substr(start_, current_ - start_);
        try {
            std::size_t used = 0;
            const double value = std::stod(text, &used);
            if (used != text.size() || !std::isfinite(value)) fail("number is outside the supported range");
            add(TokenType::Number, value);
        } catch (const std::exception&) {
            fail("invalid numeric literal");
        }
    }

    void identifier() {
        while (alpha(peek()) || digit(peek())) advance();
        const std::string text = source_.substr(start_, current_ - start_);
        static const std::unordered_map<std::string, TokenType> keywords = {
            {"and", TokenType::And}, {"or", TokenType::Or}, {"let", TokenType::Let},
            {"if", TokenType::If}, {"else", TokenType::Else}, {"while", TokenType::While},
            {"true", TokenType::True}, {"false", TokenType::False}, {"null", TokenType::Null}
        };
        const auto found = keywords.find(text);
        add(found == keywords.end() ? TokenType::Identifier : found->second);
    }
};

struct Expr;
using ExprPtr = std::shared_ptr<Expr>;
struct Expr {
    enum class Kind { Literal, Variable, Assign, Unary, Binary, Logical, Call };
    Kind kind = Kind::Literal;
    Value literal{};
    std::string name;
    TokenType op = TokenType::Eof;
    ExprPtr left;
    ExprPtr right;
    std::vector<ExprPtr> arguments;
    std::size_t line = 1;
    std::size_t column = 1;
};

struct Stmt {
    enum class Kind { Let, Expression, If, While, Block };
    Kind kind = Kind::Expression;
    std::string name;
    ExprPtr expression;
    std::vector<Stmt> body;
    std::vector<Stmt> alternate;
    std::size_t line = 1;
    std::size_t column = 1;
};

class Parser {
public:
    explicit Parser(const std::vector<Token>& tokens) : tokens_(tokens) {}
    std::vector<Stmt> parse() {
        std::vector<Stmt> statements;
        while (!check(TokenType::Eof)) statements.push_back(declaration());
        return statements;
    }
private:
    const std::vector<Token>& tokens_;
    std::size_t current_ = 0;

    const Token& peek() const { return tokens_[current_]; }
    const Token& previous() const { return tokens_[current_ - 1]; }
    bool check(TokenType type) const { return peek().type == type; }
    bool match(std::initializer_list<TokenType> types) {
        for (const auto type : types) if (check(type)) { ++current_; return true; }
        return false;
    }
    const Token& consume(TokenType type, const std::string& message) {
        if (check(type)) return tokens_[current_++];
        fail(peek(), message);
    }
    [[noreturn]] void fail(const Token& token, const std::string& message) const {
        throw Error("parser", token.line, token.column, message);
    }
    Stmt declaration() {
        if (match({TokenType::Let})) return let_declaration(previous());
        return statement();
    }
    Stmt let_declaration(const Token& start) {
        const Token& name = consume(TokenType::Identifier, "expected a variable name after 'let'");
        consume(TokenType::Equal, "expected '=' after variable name");
        ExprPtr initializer = expression();
        consume(TokenType::Semicolon, "expected ';' after variable declaration");
        Stmt result; result.kind = Stmt::Kind::Let; result.name = name.lexeme;
        result.expression = std::move(initializer); result.line = start.line; result.column = start.column;
        return result;
    }
    Stmt statement() {
        if (match({TokenType::If})) return if_statement(previous());
        if (match({TokenType::While})) return while_statement(previous());
        if (match({TokenType::LeftBrace})) return block_statement(previous());
        const Token start = peek();
        ExprPtr expr = expression();
        consume(TokenType::Semicolon, "expected ';' after expression");
        Stmt result; result.kind = Stmt::Kind::Expression; result.expression = std::move(expr);
        result.line = start.line; result.column = start.column;
        return result;
    }
    std::vector<Stmt> block_contents() {
        std::vector<Stmt> statements;
        while (!check(TokenType::RightBrace) && !check(TokenType::Eof)) statements.push_back(declaration());
        consume(TokenType::RightBrace, "expected '}' after block");
        return statements;
    }
    Stmt block_statement(const Token& start) {
        Stmt result; result.kind = Stmt::Kind::Block; result.body = block_contents();
        result.line = start.line; result.column = start.column;
        return result;
    }
    Stmt if_statement(const Token& start) {
        consume(TokenType::LeftParen, "expected '(' after 'if'");
        ExprPtr condition = expression();
        consume(TokenType::RightParen, "expected ')' after if condition");
        consume(TokenType::LeftBrace, "expected '{' before if body");
        Stmt result; result.kind = Stmt::Kind::If; result.expression = std::move(condition);
        result.body = block_contents(); result.line = start.line; result.column = start.column;
        if (match({TokenType::Else})) {
            consume(TokenType::LeftBrace, "expected '{' before else body");
            result.alternate = block_contents();
        }
        return result;
    }
    Stmt while_statement(const Token& start) {
        consume(TokenType::LeftParen, "expected '(' after 'while'");
        ExprPtr condition = expression();
        consume(TokenType::RightParen, "expected ')' after while condition");
        consume(TokenType::LeftBrace, "expected '{' before while body");
        Stmt result; result.kind = Stmt::Kind::While; result.expression = std::move(condition);
        result.body = block_contents(); result.line = start.line; result.column = start.column;
        return result;
    }

    ExprPtr make_expr(Expr::Kind kind, const Token& token) {
        auto result = std::make_shared<Expr>(); result->kind = kind;
        result->line = token.line; result->column = token.column; return result;
    }
    ExprPtr expression() { return assignment(); }
    ExprPtr assignment() {
        ExprPtr expr = logical_or();
        if (match({TokenType::Equal})) {
            const Token equals = previous();
            ExprPtr value = assignment();
            if (expr->kind != Expr::Kind::Variable)
                throw Error("parser", equals.line, equals.column, "invalid assignment target");
            auto result = make_expr(Expr::Kind::Assign, equals);
            result->name = expr->name; result->right = std::move(value); return result;
        }
        return expr;
    }
    ExprPtr logical_or() {
        ExprPtr expr = logical_and();
        while (match({TokenType::Or})) {
            const Token op = previous(); auto right = logical_and();
            auto result = make_expr(Expr::Kind::Logical, op); result->op = op.type; result->left = expr; result->right = right; expr = result;
        }
        return expr;
    }
    ExprPtr logical_and() {
        ExprPtr expr = equality();
        while (match({TokenType::And})) {
            const Token op = previous(); auto right = equality();
            auto result = make_expr(Expr::Kind::Logical, op); result->op = op.type; result->left = expr; result->right = right; expr = result;
        }
        return expr;
    }
    ExprPtr equality() {
        ExprPtr expr = comparison();
        while (match({TokenType::BangEqual, TokenType::EqualEqual})) {
            const Token op = previous(); auto right = comparison();
            auto result = make_expr(Expr::Kind::Binary, op); result->op = op.type; result->left = expr; result->right = right; expr = result;
        }
        return expr;
    }
    ExprPtr comparison() {
        ExprPtr expr = term();
        while (match({TokenType::Greater, TokenType::GreaterEqual, TokenType::Less, TokenType::LessEqual})) {
            const Token op = previous(); auto right = term();
            auto result = make_expr(Expr::Kind::Binary, op); result->op = op.type; result->left = expr; result->right = right; expr = result;
        }
        return expr;
    }
    ExprPtr term() {
        ExprPtr expr = factor();
        while (match({TokenType::Minus, TokenType::Plus})) {
            const Token op = previous(); auto right = factor();
            auto result = make_expr(Expr::Kind::Binary, op); result->op = op.type; result->left = expr; result->right = right; expr = result;
        }
        return expr;
    }
    ExprPtr factor() {
        ExprPtr expr = unary();
        while (match({TokenType::Slash, TokenType::Star})) {
            const Token op = previous(); auto right = unary();
            auto result = make_expr(Expr::Kind::Binary, op); result->op = op.type; result->left = expr; result->right = right; expr = result;
        }
        return expr;
    }
    ExprPtr unary() {
        if (match({TokenType::Bang, TokenType::Minus})) {
            const Token op = previous(); auto right = unary();
            auto result = make_expr(Expr::Kind::Unary, op); result->op = op.type; result->right = right; return result;
        }
        return call();
    }
    ExprPtr call() {
        ExprPtr expr = primary();
        while (match({TokenType::LeftParen})) {
            const Token open = previous();
            if (expr->kind != Expr::Kind::Variable)
                throw Error("parser", open.line, open.column, "only named built-ins can be called in KuroScript 0.1");
            std::vector<ExprPtr> args;
            if (!check(TokenType::RightParen)) {
                do { args.push_back(expression()); } while (match({TokenType::Comma}));
            }
            consume(TokenType::RightParen, "expected ')' after arguments");
            auto result = make_expr(Expr::Kind::Call, open); result->name = expr->name;
            result->arguments = std::move(args); expr = result;
        }
        return expr;
    }
    ExprPtr primary() {
        if (match({TokenType::False})) { auto e = make_expr(Expr::Kind::Literal, previous()); e->literal = false; return e; }
        if (match({TokenType::True})) { auto e = make_expr(Expr::Kind::Literal, previous()); e->literal = true; return e; }
        if (match({TokenType::Null})) { auto e = make_expr(Expr::Kind::Literal, previous()); e->literal = std::monostate{}; return e; }
        if (match({TokenType::Number, TokenType::String})) { auto e = make_expr(Expr::Kind::Literal, previous()); e->literal = previous().literal; return e; }
        if (match({TokenType::Identifier})) { auto e = make_expr(Expr::Kind::Variable, previous()); e->name = previous().lexeme; return e; }
        if (match({TokenType::LeftParen})) {
            ExprPtr expr = expression(); consume(TokenType::RightParen, "expected ')' after expression"); return expr;
        }
        fail(peek(), "expected an expression");
    }
};

enum class Op : std::uint8_t {
    Constant = 1, DefineGlobal, GetGlobal, SetGlobal, Pop, Duplicate,
    Negate, Not, Add, Subtract, Multiply, Divide,
    Equal, NotEqual, Greater, GreaterEqual, Less, LessEqual,
    JumpIfFalse, Jump, CallBuiltin
};

struct Instruction {
    Op op = Op::Pop;
    Value value{};
    std::string text;
    std::uint32_t operand = 0;
    std::uint32_t line = 1;
    std::uint32_t column = 1;
};

class Compiler {
public:
    std::vector<Instruction> compile(const std::vector<Stmt>& statements) {
        code_.clear();
        for (const auto& statement : statements) compile_statement(statement);
        return code_;
    }
private:
    std::vector<Instruction> code_;
    std::size_t emit(Op op, std::size_t line, std::size_t column) {
        Instruction instruction; instruction.op = op;
        instruction.line = static_cast<std::uint32_t>(line); instruction.column = static_cast<std::uint32_t>(column);
        code_.push_back(std::move(instruction)); return code_.size() - 1;
    }
    std::size_t emit_constant(Value value, std::size_t line, std::size_t column) {
        const auto index = emit(Op::Constant, line, column); code_[index].value = std::move(value); return index;
    }
    std::size_t emit_text(Op op, std::string text, std::size_t line, std::size_t column) {
        const auto index = emit(op, line, column); code_[index].text = std::move(text); return index;
    }
    void patch(std::size_t index, std::size_t target) {
        if (target > std::numeric_limits<std::uint32_t>::max())
            throw Error("compiler", 1, 1, "program is too large");
        code_[index].operand = static_cast<std::uint32_t>(target);
    }
    void compile_statement(const Stmt& statement) {
        switch (statement.kind) {
            case Stmt::Kind::Let:
                compile_expression(*statement.expression);
                emit_text(Op::DefineGlobal, statement.name, statement.line, statement.column);
                break;
            case Stmt::Kind::Expression:
                compile_expression(*statement.expression);
                emit(Op::Pop, statement.line, statement.column);
                break;
            case Stmt::Kind::Block:
                for (const auto& item : statement.body) compile_statement(item);
                break;
            case Stmt::Kind::If: {
                compile_expression(*statement.expression);
                const auto else_jump = emit(Op::JumpIfFalse, statement.line, statement.column);
                for (const auto& item : statement.body) compile_statement(item);
                if (!statement.alternate.empty()) {
                    const auto end_jump = emit(Op::Jump, statement.line, statement.column);
                    patch(else_jump, code_.size());
                    for (const auto& item : statement.alternate) compile_statement(item);
                    patch(end_jump, code_.size());
                } else {
                    patch(else_jump, code_.size());
                }
                break;
            }
            case Stmt::Kind::While: {
                const auto loop_start = code_.size();
                compile_expression(*statement.expression);
                const auto exit_jump = emit(Op::JumpIfFalse, statement.line, statement.column);
                for (const auto& item : statement.body) compile_statement(item);
                const auto back = emit(Op::Jump, statement.line, statement.column);
                patch(back, loop_start);
                patch(exit_jump, code_.size());
                break;
            }
        }
    }
    void compile_expression(const Expr& expression) {
        switch (expression.kind) {
            case Expr::Kind::Literal:
                emit_constant(expression.literal, expression.line, expression.column); break;
            case Expr::Kind::Variable:
                emit_text(Op::GetGlobal, expression.name, expression.line, expression.column); break;
            case Expr::Kind::Assign:
                compile_expression(*expression.right);
                emit(Op::Duplicate, expression.line, expression.column);
                emit_text(Op::SetGlobal, expression.name, expression.line, expression.column);
                break;
            case Expr::Kind::Unary:
                compile_expression(*expression.right);
                emit(expression.op == TokenType::Minus ? Op::Negate : Op::Not, expression.line, expression.column);
                break;
            case Expr::Kind::Binary:
                compile_expression(*expression.left);
                compile_expression(*expression.right);
                switch (expression.op) {
                    case TokenType::Plus: emit(Op::Add, expression.line, expression.column); break;
                    case TokenType::Minus: emit(Op::Subtract, expression.line, expression.column); break;
                    case TokenType::Star: emit(Op::Multiply, expression.line, expression.column); break;
                    case TokenType::Slash: emit(Op::Divide, expression.line, expression.column); break;
                    case TokenType::EqualEqual: emit(Op::Equal, expression.line, expression.column); break;
                    case TokenType::BangEqual: emit(Op::NotEqual, expression.line, expression.column); break;
                    case TokenType::Greater: emit(Op::Greater, expression.line, expression.column); break;
                    case TokenType::GreaterEqual: emit(Op::GreaterEqual, expression.line, expression.column); break;
                    case TokenType::Less: emit(Op::Less, expression.line, expression.column); break;
                    case TokenType::LessEqual: emit(Op::LessEqual, expression.line, expression.column); break;
                    default: throw Error("compiler", expression.line, expression.column, "unsupported binary operator");
                }
                break;
            case Expr::Kind::Logical: {
                compile_expression(*expression.left);
                const auto short_circuit = emit(Op::JumpIfFalse, expression.line, expression.column);
                if (expression.op == TokenType::And) {
                    compile_expression(*expression.right);
                    const auto end = emit(Op::Jump, expression.line, expression.column);
                    patch(short_circuit, code_.size());
                    emit_constant(false, expression.line, expression.column);
                    patch(end, code_.size());
                } else {
                    emit_constant(true, expression.line, expression.column);
                    const auto end = emit(Op::Jump, expression.line, expression.column);
                    patch(short_circuit, code_.size());
                    compile_expression(*expression.right);
                    patch(end, code_.size());
                }
                break;
            }
            case Expr::Kind::Call: {
                static const std::unordered_map<std::string, std::size_t> builtins = {
                    {"print", 1}, {"len", 1}, {"type", 1}
                };
                const auto found = builtins.find(expression.name);
                if (found == builtins.end())
                    throw Error("compiler", expression.line, expression.column, "unknown function '" + expression.name + "'");
                if (expression.arguments.size() != found->second)
                    throw Error("compiler", expression.line, expression.column,
                                "'" + expression.name + "' expects " + std::to_string(found->second) + " argument(s)");
                for (const auto& argument : expression.arguments) compile_expression(*argument);
                const auto index = emit_text(Op::CallBuiltin, expression.name, expression.line, expression.column);
                code_[index].operand = static_cast<std::uint32_t>(expression.arguments.size());
                break;
            }
        }
    }
};

class VM {
public:
    void execute(const std::vector<Instruction>& code) {
        std::vector<Value> stack;
        std::size_t ip = 0;
        auto pop = [&](const Instruction& instruction) -> Value {
            if (stack.empty()) runtime_error(instruction, "internal stack underflow");
            Value value = std::move(stack.back()); stack.pop_back(); return value;
        };
        auto require_number = [&](const Value& value, const Instruction& instruction) -> double {
            if (const auto* number = std::get_if<double>(&value)) return *number;
            runtime_error(instruction, "expected Number, received " + value_type(value));
        };
        auto require_bool = [&](const Value& value, const Instruction& instruction) -> bool {
            if (const auto* boolean = std::get_if<bool>(&value)) return *boolean;
            runtime_error(instruction, "expected Bool, received " + value_type(value));
        };
        auto push_finite = [&](double value, const Instruction& instruction) {
            if (!std::isfinite(value)) runtime_error(instruction, "numeric overflow produced a non-finite value");
            stack.emplace_back(value);
        };
        while (ip < code.size()) {
            const Instruction& instruction = code[ip++];
            switch (instruction.op) {
                case Op::Constant: stack.push_back(instruction.value); break;
                case Op::DefineGlobal: {
                    Value value = pop(instruction); globals_[instruction.text] = std::move(value); break;
                }
                case Op::GetGlobal: {
                    const auto found = globals_.find(instruction.text);
                    if (found == globals_.end()) runtime_error(instruction, "undefined variable '" + instruction.text + "'");
                    stack.push_back(found->second); break;
                }
                case Op::SetGlobal: {
                    if (stack.empty()) runtime_error(instruction, "internal stack underflow");
                    auto found = globals_.find(instruction.text);
                    if (found == globals_.end()) runtime_error(instruction, "cannot assign to undefined variable '" + instruction.text + "'");
                    found->second = stack.back(); break;
                }
                case Op::Pop: (void)pop(instruction); break;
                case Op::Duplicate:
                    if (stack.empty()) runtime_error(instruction, "internal stack underflow");
                    stack.push_back(stack.back()); break;
                case Op::Negate: {
                    const double value = require_number(pop(instruction), instruction);
                    push_finite(-value, instruction); break;
                }
                case Op::Not: {
                    const bool value = require_bool(pop(instruction), instruction);
                    stack.emplace_back(!value); break;
                }
                case Op::Add: {
                    Value right = pop(instruction); Value left = pop(instruction);
                    if (const auto* a = std::get_if<double>(&left)) {
                        if (const auto* b = std::get_if<double>(&right)) { push_finite(*a + *b, instruction); break; }
                    }
                    if (const auto* a = std::get_if<std::string>(&left)) {
                        if (const auto* b = std::get_if<std::string>(&right)) { stack.emplace_back(*a + *b); break; }
                    }
                    runtime_error(instruction, "'+' requires two Numbers or two Strings");
                }
                case Op::Subtract: case Op::Multiply: case Op::Divide: {
                    const double right = require_number(pop(instruction), instruction);
                    const double left = require_number(pop(instruction), instruction);
                    if (instruction.op == Op::Subtract) push_finite(left - right, instruction);
                    else if (instruction.op == Op::Multiply) push_finite(left * right, instruction);
                    else {
                        if (right == 0.0) runtime_error(instruction, "division by zero");
                        push_finite(left / right, instruction);
                    }
                    break;
                }
                case Op::Equal: case Op::NotEqual: {
                    const Value right = pop(instruction); const Value left = pop(instruction);
                    const bool equal = left == right;
                    stack.emplace_back(instruction.op == Op::Equal ? equal : !equal); break;
                }
                case Op::Greater: case Op::GreaterEqual: case Op::Less: case Op::LessEqual: {
                    const double right = require_number(pop(instruction), instruction);
                    const double left = require_number(pop(instruction), instruction);
                    bool result = false;
                    if (instruction.op == Op::Greater) result = left > right;
                    else if (instruction.op == Op::GreaterEqual) result = left >= right;
                    else if (instruction.op == Op::Less) result = left < right;
                    else result = left <= right;
                    stack.emplace_back(result); break;
                }
                case Op::JumpIfFalse: {
                    const bool condition = require_bool(pop(instruction), instruction);
                    if (!condition) {
                        if (instruction.operand > code.size()) runtime_error(instruction, "invalid jump target");
                        ip = instruction.operand;
                    }
                    break;
                }
                case Op::Jump:
                    if (instruction.operand > code.size()) runtime_error(instruction, "invalid jump target");
                    ip = instruction.operand; break;
                case Op::CallBuiltin: {
                    std::vector<Value> args(instruction.operand);
                    for (std::size_t i = instruction.operand; i > 0; --i) args[i - 1] = pop(instruction);
                    if (instruction.text == "print") {
                        output_.push_back(value_string(args[0])); stack.emplace_back(std::monostate{});
                    } else if (instruction.text == "len") {
                        const auto* text = std::get_if<std::string>(&args[0]);
                        if (!text) runtime_error(instruction, "len() expects a String");
                        stack.emplace_back(static_cast<double>(text->size()));
                    } else if (instruction.text == "type") {
                        stack.emplace_back(value_type(args[0]));
                    } else {
                        runtime_error(instruction, "unknown built-in '" + instruction.text + "'");
                    }
                    break;
                }
            }
        }
    }

    std::vector<std::string> take_output() {
        auto result = std::move(output_); output_.clear(); return result;
    }
private:
    std::unordered_map<std::string, Value> globals_;
    std::vector<std::string> output_;
    [[noreturn]] static void runtime_error(const Instruction& instruction, const std::string& message) {
        throw Error("runtime", instruction.line, instruction.column, message);
    }
};

const char* op_name(Op op) {
    switch (op) {
        case Op::Constant: return "CONST"; case Op::DefineGlobal: return "DEFINE_GLOBAL";
        case Op::GetGlobal: return "GET_GLOBAL"; case Op::SetGlobal: return "SET_GLOBAL";
        case Op::Pop: return "POP"; case Op::Duplicate: return "DUP";
        case Op::Negate: return "NEGATE"; case Op::Not: return "NOT";
        case Op::Add: return "ADD"; case Op::Subtract: return "SUB"; case Op::Multiply: return "MUL";
        case Op::Divide: return "DIV"; case Op::Equal: return "EQUAL"; case Op::NotEqual: return "NOT_EQUAL";
        case Op::Greater: return "GREATER"; case Op::GreaterEqual: return "GREATER_EQUAL";
        case Op::Less: return "LESS"; case Op::LessEqual: return "LESS_EQUAL";
        case Op::JumpIfFalse: return "JUMP_IF_FALSE"; case Op::Jump: return "JUMP";
        case Op::CallBuiltin: return "CALL_BUILTIN";
    }
    return "UNKNOWN";
}

void disassemble(const std::vector<Instruction>& code, std::ostream& out) {
    for (std::size_t i = 0; i < code.size(); ++i) {
        const auto& item = code[i];
        out << std::setw(4) << i << "  " << std::left << std::setw(16) << op_name(item.op) << std::right;
        if (item.op == Op::Constant) out << value_string(item.value);
        else if (item.op == Op::DefineGlobal || item.op == Op::GetGlobal || item.op == Op::SetGlobal) out << item.text;
        else if (item.op == Op::Jump || item.op == Op::JumpIfFalse) out << item.operand;
        else if (item.op == Op::CallBuiltin) out << item.text << " " << item.operand;
        out << "  ; " << item.line << ':' << item.column << '\n';
    }
}

// Kuro bytecode is explicitly little-endian and versioned so files are portable
// across host architectures. It is a development format, not a stable ABI yet.
void write_u8(std::ostream& out, std::uint8_t value) { out.put(static_cast<char>(value)); if (!out) throw std::runtime_error("failed writing bytecode"); }
void write_u32(std::ostream& out, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) write_u8(out, static_cast<std::uint8_t>((value >> (i * 8)) & 0xff));
}
void write_string(std::ostream& out, const std::string& value) {
    if (value.size() > 1'000'000) throw std::runtime_error("bytecode string is too large");
    write_u32(out, static_cast<std::uint32_t>(value.size())); out.write(value.data(), static_cast<std::streamsize>(value.size()));
    if (!out) throw std::runtime_error("failed writing bytecode string");
}
void write_value(std::ostream& out, const Value& value) {
    if (std::holds_alternative<std::monostate>(value)) write_u8(out, 0);
    else if (const auto* number = std::get_if<double>(&value)) {
        write_u8(out, 1); std::uint64_t bits = 0; std::memcpy(&bits, number, sizeof(bits));
        for (int i = 0; i < 8; ++i) write_u8(out, static_cast<std::uint8_t>((bits >> (i * 8)) & 0xff));
    } else if (const auto* boolean = std::get_if<bool>(&value)) write_u8(out, *boolean ? 2 : 3);
    else { write_u8(out, 4); write_string(out, std::get<std::string>(value)); }
}
void write_bytecode(const std::vector<Instruction>& code, const std::filesystem::path& path) {
    if (code.size() > std::numeric_limits<std::uint32_t>::max())
        throw std::runtime_error("program has too many bytecode instructions");
    std::ofstream out(path, std::ios::binary);
    if (!out) throw std::runtime_error("cannot open output file '" + path.string() + "'");
    out.write("KURO", 4); write_u8(out, 1); write_u32(out, static_cast<std::uint32_t>(code.size()));
    for (const auto& item : code) {
        write_u8(out, static_cast<std::uint8_t>(item.op)); write_u32(out, item.line); write_u32(out, item.column);
        switch (item.op) {
            case Op::Constant: write_value(out, item.value); break;
            case Op::DefineGlobal: case Op::GetGlobal: case Op::SetGlobal: write_string(out, item.text); break;
            case Op::Jump: case Op::JumpIfFalse: write_u32(out, item.operand); break;
            case Op::CallBuiltin: write_string(out, item.text); write_u32(out, item.operand); break;
            default: break;
        }
    }
}

std::uint8_t read_u8(std::istream& in) {
    const int c = in.get(); if (c == EOF) throw std::runtime_error("truncated bytecode file");
    return static_cast<std::uint8_t>(c);
}
std::uint32_t read_u32(std::istream& in) {
    std::uint32_t value = 0; for (int i = 0; i < 4; ++i) value |= static_cast<std::uint32_t>(read_u8(in)) << (i * 8); return value;
}
std::string read_string(std::istream& in) {
    const auto size = read_u32(in); if (size > 1'000'000) throw std::runtime_error("bytecode string exceeds safety limit");
    std::string value(size, '\0'); in.read(value.data(), static_cast<std::streamsize>(size));
    if (!in) throw std::runtime_error("truncated bytecode string");
    return value;
}
Value read_value(std::istream& in) {
    switch (read_u8(in)) {
        case 0: return std::monostate{};
        case 1: {
            std::uint64_t bits = 0; for (int i = 0; i < 8; ++i) bits |= static_cast<std::uint64_t>(read_u8(in)) << (i * 8);
            double value = 0; std::memcpy(&value, &bits, sizeof(value));
            if (!std::isfinite(value)) throw std::runtime_error("non-finite number in bytecode");
            return value;
        }
        case 2: return true;
        case 3: return false;
        case 4: return read_string(in);
        default: throw std::runtime_error("invalid constant tag in bytecode");
    }
}
std::vector<Instruction> read_bytecode(const std::filesystem::path& path) {
    std::error_code size_error;
    const auto file_size = std::filesystem::file_size(path, size_error);
    if (!size_error && file_size > 64ULL * 1024ULL * 1024ULL)
        throw std::runtime_error("bytecode file exceeds the 64 MiB development limit");
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open bytecode file '" + path.string() + "'");
    char magic[4]{}; in.read(magic, 4);
    if (!in || std::string(magic, 4) != "KURO") throw std::runtime_error("not a Kuro bytecode file");
    const auto version = read_u8(in); if (version != 1) throw std::runtime_error("unsupported Kuro bytecode version " + std::to_string(version));
    const auto count = read_u32(in); if (count > 1'000'000) throw std::runtime_error("bytecode instruction count exceeds safety limit");
    std::vector<Instruction> code; code.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        Instruction item;
        const auto raw_op = read_u8(in);
        if (raw_op < static_cast<std::uint8_t>(Op::Constant) || raw_op > static_cast<std::uint8_t>(Op::CallBuiltin))
            throw std::runtime_error("unknown opcode in bytecode");
        item.op = static_cast<Op>(raw_op); item.line = read_u32(in); item.column = read_u32(in);
        switch (item.op) {
            case Op::Constant: item.value = read_value(in); break;
            case Op::DefineGlobal: case Op::GetGlobal: case Op::SetGlobal: item.text = read_string(in); break;
            case Op::Jump: case Op::JumpIfFalse: item.operand = read_u32(in); break;
            case Op::CallBuiltin: item.text = read_string(in); item.operand = read_u32(in); if (item.operand > 64) throw std::runtime_error("invalid built-in argument count"); break;
            default: break;
        }
        code.push_back(std::move(item));
    }
    if (in.peek() != EOF) throw std::runtime_error("unexpected trailing data in bytecode file");
    for (const auto& item : code) {
        if ((item.op == Op::Jump || item.op == Op::JumpIfFalse) && item.operand > code.size())
            throw std::runtime_error("bytecode contains an invalid jump target");
    }
    return code;
}

std::string read_text_file(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("cannot open source file '" + path.string() + "'");
    std::ostringstream contents; contents << input.rdbuf();
    if (!input.good() && !input.eof()) throw std::runtime_error("failed reading source file '" + path.string() + "'");
    return contents.str();
}
std::vector<Instruction> compile_source(const std::string& source) {
    Lexer lexer(source); auto tokens = lexer.scan();
    Parser parser(tokens); auto syntax = parser.parse();
    Compiler compiler; return compiler.compile(syntax);
}
void print_output(VM& vm) { for (const auto& line : vm.take_output()) std::cout << line << '\n'; }
void print_error(const std::string& label, const Error& error) {
    std::cerr << label;
    if (error.line() > 0) std::cerr << ':' << error.line() << ':' << error.column();
    std::cerr << ": " << error.phase() << " error: " << error.what() << '\n';
}
void usage(std::ostream& out) {
    out << "KuroScript 0.1.0-dev\n"
        << "Usage:\n"
        << "  kuro run <file.kuro|file.kbc>\n"
        << "  kuro check <file.kuro>\n"
        << "  kuro compile <file.kuro> [-o file.kbc]\n"
        << "  kuro disasm <file.kuro|file.kbc>\n"
        << "  kuro repl\n"
        << "  kuro version\n";
}
int repl() {
    VM vm; std::string line;
    std::cout << "KuroScript 0.1.0-dev REPL. Enter .exit to leave.\n";
    while (true) {
        std::cout << "kuro> " << std::flush;
        if (!std::getline(std::cin, line)) break;
        if (line == ".exit" || line == ".quit") break;
        if (line == ".help") { std::cout << "Enter a KuroScript statement ending in ';'. Commands: .help, .exit\n"; continue; }
        if (line.empty()) continue;
        try { auto code = compile_source(line); vm.execute(code); print_output(vm); }
        catch (const Error& error) { print_error("<repl>", error); }
        catch (const std::exception& error) { std::cerr << "<repl>: " << error.what() << '\n'; }
    }
    return 0;
}

int main_entry(int argc, char** argv) {
    if (argc < 2) { usage(std::cerr); return 2; }
    const std::string command = argv[1];
    if (command == "version" || command == "--version" || command == "-V") {
        std::cout << "KuroScript 0.1.0-dev\n"; return 0;
    }
    if (command == "help" || command == "--help" || command == "-h") { usage(std::cout); return 0; }
    if (command == "repl") return repl();
    if (argc < 3) { usage(std::cerr); return 2; }
    const std::filesystem::path input_path(argv[2]);
    try {
        std::vector<Instruction> code;
        if (input_path.extension() == ".kbc") code = read_bytecode(input_path);
        else code = compile_source(read_text_file(input_path));

        if (command == "check") {
            std::cout << "OK: " << input_path.string() << " compiled successfully (" << code.size() << " bytecode instructions).\n";
            return 0;
        }
        if (command == "compile") {
            if (input_path.extension() == ".kbc") throw std::runtime_error("compile expects a .kuro source file");
            std::filesystem::path output_path;
            if (argc >= 5 && std::string(argv[3]) == "-o") output_path = argv[4];
            else if (argc == 3) { output_path = input_path; output_path.replace_extension(".kbc"); }
            else { usage(std::cerr); return 2; }
            write_bytecode(code, output_path);
            std::cout << "Compiled " << input_path.string() << " -> " << output_path.string() << " (" << code.size() << " instructions).\n";
            return 0;
        }
        if (command == "disasm") { disassemble(code, std::cout); return 0; }
        if (command == "run") { VM vm; vm.execute(code); print_output(vm); return 0; }
        usage(std::cerr); return 2;
    } catch (const Error& error) {
        print_error(input_path.string(), error); return 1;
    } catch (const std::exception& error) {
        std::cerr << input_path.string() << ": " << error.what() << '\n'; return 1;
    }
}

} // namespace kuro

int main(int argc, char** argv) { return kuro::main_entry(argc, argv); }
