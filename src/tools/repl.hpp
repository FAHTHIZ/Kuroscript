// `kuro repl`: an interactive read-eval-print loop on the bytecode VM.
#pragma once

#include <istream>
#include <string>

namespace kuro {

struct ReplOptions {
    bool interactive = true; // print the banner and prompts
    std::string version = "0.2.0-dev";
};

// Reads entries from `in` until end of input or `:quit`. Returns the process exit code
// (0, or the code passed to exit() by the program).
int run_repl(std::istream& in, const ReplOptions& options);

// Bracket depth of `text`, ignoring strings, characters inside them and // comments. The REPL
// keeps reading lines while this is positive. Exposed for tests.
int repl_open_depth(const std::string& text);

} // namespace kuro
