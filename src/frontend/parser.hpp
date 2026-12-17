#pragma once

#include "frontend/ast.hpp"
#include "frontend/lexer.hpp"

namespace kuro {

// Parses one source file. Errors are reported to `diags`; the parser recovers
// at statement boundaries so editors receive multiple diagnostics at once.
std::unique_ptr<Module> parse_module(const std::string& source, int file, DiagnosticBag& diags);

// Parses a single expression (used by the REPL and interpolation).
ExprP parse_expression_source(const std::string& source, int file, int line, int col, DiagnosticBag& diags);

} // namespace kuro
