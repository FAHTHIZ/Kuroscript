#include "driver/project.hpp"

#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace kuro {
namespace fs = std::filesystem;

std::string Project::entry_path() const { return (fs::path(root) / entry).lexically_normal().generic_string(); }
std::string Project::target_dir() const { return (fs::path(root) / "target").lexically_normal().generic_string(); }

bool valid_package_name(const std::string& name) {
    if (name.empty() || name.size() > 64) return false;
    const unsigned char first = static_cast<unsigned char>(name[0]);
    if (!std::islower(first) && name[0] != '_') return false;
    for (char ch : name) {
        const unsigned char u = static_cast<unsigned char>(ch);
        if (!(std::islower(u) || std::isdigit(u) || ch == '_' || ch == '-')) return false;
    }
    return true;
}

namespace {

std::string trim(const std::string& s) {
    std::size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) --b;
    return s.substr(a, b - a);
}

// Parses a basic TOML string starting at s[i] == '"'. Returns false on error.
bool parse_string(const std::string& s, std::size_t& i, std::string& out, std::string& why) {
    ++i;
    while (i < s.size() && s[i] != '"') {
        char ch = s[i++];
        if (ch == '\\') {
            if (i >= s.size()) break;
            const char e = s[i++];
            switch (e) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case 'n': out += '\n'; break;
            case 't': out += '\t'; break;
            default: why = std::string("unsupported escape '\\") + e + "'"; return false;
            }
        } else {
            out += ch;
        }
    }
    if (i >= s.size()) { why = "unterminated string"; return false; }
    ++i;
    return true;
}

} // namespace

bool parse_manifest(const std::string& text, Project& out, std::string& error) {
    std::istringstream in(text);
    std::string line, section;
    int lineno = 0;
    bool saw_package = false;
    auto fail = [&](const std::string& msg) { error = "line " + std::to_string(lineno) + ": " + msg; return false; };
    while (std::getline(in, line)) {
        ++lineno;
        std::string t = trim(line);
        if (t.empty() || t[0] == '#') continue;
        if (t[0] == '[') {
            const auto close = t.find(']');
            if (close == std::string::npos) return fail("expected ']'");
            const std::string rest = trim(t.substr(close + 1));
            if (!rest.empty() && rest[0] != '#') return fail("unexpected text after section header");
            section = trim(t.substr(1, close - 1));
            if (section == "package") saw_package = true;
            else if (section == "dependencies") {}
            else return fail("unknown section [" + section + "]");
            continue;
        }
        const auto eq = t.find('=');
        if (eq == std::string::npos) return fail("expected 'key = \"value\"'");
        const std::string key = trim(t.substr(0, eq));
        std::string rest = trim(t.substr(eq + 1));
        if (rest.empty() || rest[0] != '"') return fail("value of '" + key + "' must be a string in double quotes");
        std::size_t i = 0;
        std::string value, why;
        if (!parse_string(rest, i, value, why)) return fail(why);
        const std::string after = trim(rest.substr(i));
        if (!after.empty() && after[0] != '#') return fail("unexpected text after value");
        if (section == "dependencies")
            return fail("dependencies are not supported yet (the package manager is not implemented)");
        if (section != "package") return fail("'" + key + "' must be inside [package]");
        if (key == "name") out.name = value;
        else if (key == "version") out.version = value;
        else if (key == "entry") out.entry = value;
        else if (key == "description" || key == "license" || key == "authors") {}
        else return fail("unknown key '" + key + "' in [package]");
    }
    if (!saw_package) { error = "missing [package] section"; return false; }
    if (out.name.empty()) { error = "[package] needs a name"; return false; }
    if (!valid_package_name(out.name)) {
        error = "invalid package name '" + out.name + "' (use lowercase letters, digits, '_' and '-', starting with a letter)";
        return false;
    }
    if (out.version.empty()) out.version = "0.1.0";
    if (out.entry.empty()) out.entry = "src/main.kuro";
    return true;
}

bool find_project(const std::string& start, Project& out, std::string& error) {
    error.clear();
    std::error_code ec;
    fs::path dir = fs::absolute(start, ec);
    if (ec) return false;
    while (true) {
        const fs::path m = dir / "kuro.toml";
        if (fs::is_regular_file(m, ec)) {
            std::ifstream f(m, std::ios::binary);
            std::stringstream ss;
            ss << f.rdbuf();
            out = Project{};
            out.root = dir.generic_string();
            out.manifest = m.generic_string();
            if (!parse_manifest(ss.str(), out, error)) { error = out.manifest + ": " + error; return false; }
            return true;
        }
        if (!dir.has_parent_path() || dir.parent_path() == dir) return false;
        dir = dir.parent_path();
    }
}

bool create_project(const std::string& dir, std::string& error) {
    std::error_code ec;
    const fs::path root(dir);
    const std::string name = root.filename().string();
    if (!valid_package_name(name)) {
        error = "invalid package name '" + name + "' (use lowercase letters, digits, '_' and '-', starting with a letter)";
        return false;
    }
    if (fs::exists(root, ec) && !(fs::is_directory(root, ec) && fs::is_empty(root, ec))) {
        error = "'" + dir + "' already exists and is not empty";
        return false;
    }
    fs::create_directories(root / "src", ec);
    if (ec) { error = "cannot create '" + dir + "': " + ec.message(); return false; }
    auto write = [&](const fs::path& p, const std::string& body) {
        std::ofstream f(p, std::ios::binary);
        f << body;
        if (!f) { error = "cannot write '" + p.generic_string() + "'"; return false; }
        return true;
    };
    return write(root / "kuro.toml",
                 "[package]\n"
                 "name = \"" + name + "\"\n"
                 "version = \"0.1.0\"\n"
                 "entry = \"src/main.kuro\"\n") &&
           write(root / "src" / "main.kuro",
                 "/// Returns a friendly greeting for `name`.\n"
                 "fn greet(name: String) -> String {\n"
                 "    return \"Hello, {name}!\"\n"
                 "}\n"
                 "\n"
                 "print(greet(\"world\"))\n"
                 "\n"
                 "test \"greet\" {\n"
                 "    assert(greet(\"Kuro\") == \"Hello, Kuro!\")\n"
                 "}\n") &&
           write(root / ".gitignore", "/target/\n*.kbc\n") &&
           write(root / "README.md",
                 "# " + name + "\n\n"
                 "A KuroScript project.\n\n"
                 "```sh\n"
                 "kuro run        # run src/main.kuro on the VM\n"
                 "kuro test       # run the test blocks\n"
                 "kuro build      # native executable in target/\n"
                 "kuro doc        # API docs in target/doc/\n"
                 "```\n");
}

} // namespace kuro
