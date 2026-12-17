#include "driver/pipeline.hpp"

#include "frontend/parser.hpp"

#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

namespace kuro {

namespace fs = std::filesystem;

bool read_text_file(const std::string& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

static std::string normalize(const std::string& p) {
    std::error_code ec;
    fs::path abs = fs::weakly_canonical(fs::path(p), ec);
    if (ec) abs = fs::absolute(fs::path(p), ec);
    return abs.lexically_normal().generic_string();
}

void compile_source(Compilation& c, const std::string& path, const std::string& text, CompileOptions options) {
    std::set<std::string> seen;
    seen.insert(normalize(path));
    // Breadth-first over imports; module 0 is the root file.
    const int root = c.sources.add(path, text);
    std::vector<int> queue{root};
    for (std::size_t qi = 0; qi < queue.size(); ++qi) {
        const int file = queue[qi];
        auto module = parse_module(c.sources.get(file).text, file, c.diags);
        module->file = file;
        const fs::path dir = fs::path(c.sources.get(file).path).parent_path();
        for (auto& imp : module->imports) {
            const fs::path target = dir / fs::path(imp.path);
            const std::string key = normalize(target.string());
            if (!seen.insert(key).second) continue;
            std::string contents;
            bool found = false;
            if (options.overlays) {
                for (auto& [p, t] : *options.overlays)
                    if (normalize(p) == key) { contents = t; found = true; break; }
            }
            if (!found) found = read_text_file(target.string(), contents);
            if (!found) {
                c.diags.error("import", imp.span, "cannot read imported file '" + imp.path + "'",
                              "paths are relative to the importing file");
                continue;
            }
            queue.push_back(c.sources.add(target.lexically_normal().generic_string(), contents));
        }
        c.program->modules.push_back(std::move(module));
    }
    if (c.diags.has_errors()) { c.ok = false; return; }
    c.ok = check_program(*c.program, c.diags, options.check);
}

std::vector<std::string> file_names(const Compilation& c) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < c.sources.size(); ++i) out.push_back(c.sources.get(static_cast<int>(i)).path);
    return out;
}

} // namespace kuro
