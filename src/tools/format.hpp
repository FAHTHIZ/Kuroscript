// Source formatter: `kuro fmt`.
//
// The formatter works on the token stream (with comments), not on the AST, so it never
// drops comments and never needs to reprint every syntactic form. It keeps the author's
// line breaks and normalises everything else: indentation (4 spaces per open bracket
// line), spacing between tokens, blank lines (at most one, none just inside braces),
// trailing whitespace, redundant end-of-line semicolons and the final newline.
//
// Safety: the result is re-lexed and must produce the same tokens as the input
// (ignoring semicolons, whose explicit/implicit form may change). If it does not, the
// formatter reports an internal error instead of returning changed code.
#pragma once

#include <string>

namespace kuro {

struct FormatResult {
    bool ok = false;
    std::string output;  // formatted source when ok
    std::string error;   // reason when !ok (lex error or internal check failure)
};

FormatResult format_source(const std::string& source);

} // namespace kuro
