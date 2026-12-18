// Front-end pipeline shared by the command-line driver, the language server and tests:
// loads a root file and its imports, parses, and type checks.
#pragma once

#include "sema/checker.hpp"
#include "support/diag.hpp"

#include <map>
#include <memory>
#include <string>

namespace kuro {

struct Compilation {
    SourceManager sources;
    DiagnosticBag diags;
    std::unique_ptr<Program> program = std::make_unique<Program>();
    bool ok = false;
};

// Reads a file from disk. Returns false if it cannot be read.
bool read_text_file(const std::string& path, std::string& out);

struct CompileOptions {
    CheckOptions check;
    // In-memory file contents that override disk (used by the language server).
    const std::map<std::string, std::string>* overlays = nullptr;
};

// Compiles `path` (with `text` as its contents) and everything it imports.
void compile_source(Compilation& c, const std::string& path, const std::string& text, CompileOptions options = {});

std::vector<std::string> file_names(const Compilation& c);

// True for sources built into the compiler (the prelude): they have no file on disk, so
// tools neither document them as user code nor offer to navigate into or rename them.
bool is_builtin_source(const Compilation& c, int file);

} // namespace kuro
