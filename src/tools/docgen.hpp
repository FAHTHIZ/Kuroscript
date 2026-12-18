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

// Renders the Markdown produced by generate_docs (and the CommonMark subset used in `///`
// comments: headings, paragraphs, `-` lists, fenced code, `code`, **bold**, [links](...)) as a
// self-contained HTML page. Links to other `.md` pages are rewritten to `.html`.
std::string markdown_to_html(const std::string& markdown, const std::string& title);

// An index.html listing the pages; `files[i]` is the output file name of `pages[i]`.
std::string docs_index_html(const std::vector<DocPage>& pages, const std::vector<std::string>& files);

} // namespace kuro
