// Lowers a type-checked Program to bytecode.
#pragma once

#include "backend/bytecode.hpp"
#include "sema/checker.hpp"

#include <string>
#include <vector>

namespace kuro {

// `files` maps source-manager file ids to display names (used for stack traces).
// Function i in the module corresponds to Program::fns[i]; the script entry and
// test bodies are appended after them.
bc::Module generate_bytecode(Program& program, const std::vector<std::string>& files);

} // namespace kuro
