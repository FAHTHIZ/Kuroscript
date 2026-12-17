// Documentation generator: turns the checker's symbol table and `///` comments into Markdown.
#pragma once

#include "driver/pipeline.hpp"

#include <string>
#include <vector>

namespace kuro {

struct DocPage {
    std::string source_path;  // the .kuro file documented
    std::string name;         // file stem, used for the output file name
    std::string markdown;
};

// One page per source file in the compilation (root first, then imports).
// Declarations whose names start with '_' are treated as private and omitted.
std::vector<DocPage> generate_docs(const Compilation& c);

} // namespace kuro
