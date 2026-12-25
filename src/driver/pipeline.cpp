#include "driver/pipeline.hpp"

#include "frontend/parser.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

namespace kuro {

namespace prelude_files {
struct File { const char* name; const char* data; std::size_t size; };
extern const File files[];
extern const std::size_t file_count;
} // namespace prelude_files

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

// The prelude is parsed like any other module and appended last, after the user's modules.
// A program that declares its own type with a prelude name keeps its own declaration: that
// whole prelude module is then left out. A program's own function or constant with the name of
// a prelude function replaces just that function. Either way user code is never broken by a new
// prelude name. Prelude functions therefore never call each other.
// True when `word` occurs in `text` as a whole identifier (a conservative "might be used").
static bool mentions(const std::string& text, const std::string& word) {
    auto ident = [](char ch) { return std::isalnum(static_cast<unsigned char>(ch)) || ch == '_'; };
    for (std::size_t at = text.find(word); at != std::string::npos; at = text.find(word, at + 1)) {
        const bool left = at == 0 || !ident(text[at - 1]);
        const bool right = at + word.size() >= text.size() || !ident(text[at + word.size()]);
        if (left && right) return true;
    }
    return false;
}

static void add_prelude(Compilation& c) {
    // Copies: adding the prelude's own sources below may move the stored texts.
    std::vector<std::string> user_texts;
    for (auto& m : c.program->modules) user_texts.push_back(c.sources.get(m->file).text);
    std::set<std::string> user_types;
    std::set<std::string> user_values;
    for (auto& m : c.program->modules) {
        for (auto& s : m->structs) user_types.insert(s->name);
        for (auto& e : m->enums) user_types.insert(e->name);
        for (auto& t : m->traits) user_types.insert(t->name);
        for (auto& f : m->functions) user_values.insert(f->name);
        for (auto& k : m->consts) user_values.insert(k->name);
    }
    for (std::size_t i = 0; i < prelude_files::file_count; ++i) {
        const auto& f = prelude_files::files[i];
        const int file = c.sources.add(std::string("<prelude>/") + f.name, std::string(f.data, f.size));
        auto module = parse_module(c.sources.get(file).text, file, c.diags);
        module->file = file;
        bool clash = false;
        for (auto& e : module->enums) clash = clash || user_types.count(e->name) > 0;
        for (auto& s : module->structs) clash = clash || user_types.count(s->name) > 0;
        for (auto& t : module->traits) clash = clash || user_types.count(t->name) > 0;
        if (clash) continue;
        auto& fns = module->functions;
        // Non-generic functions would be compiled into every program, so they are kept only when
        // some user file mentions their name. Generic ones cost nothing until instantiated.
        auto unused = [&](const std::string& name) {
            return std::none_of(user_texts.begin(), user_texts.end(), [&](const std::string& t) { return mentions(t, name); });
        };
        fns.erase(std::remove_if(fns.begin(), fns.end(),
                                 [&](const auto& f) {
                                     return user_values.count(f->name) > 0 || (f->type_params.empty() && unused(f->name));
                                 }),
                  fns.end());
        c.program->modules.push_back(std::move(module));
    }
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
    if (!c.diags.has_errors()) add_prelude(c);
    if (c.diags.has_errors()) { c.ok = false; return; }
    CheckOptions check = options.check;
    for (auto& m : c.program->modules)
        if (is_builtin_source(c, m->file)) check.builtin_files.insert(m->file);
    c.ok = check_program(*c.program, c.diags, check);
}

bool is_builtin_source(const Compilation& c, int file) {
    if (file < 0) return true; // compiler-synthesized definitions (tuple types)
    const std::string& p = c.sources.get(file).path;
    return !p.empty() && p[0] == '<' && file != 0;
}

std::vector<std::string> file_names(const Compilation& c) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < c.sources.size(); ++i) out.push_back(c.sources.get(static_cast<int>(i)).path);
    return out;
}

} // namespace kuro
