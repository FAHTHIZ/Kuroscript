// Project manifests (`kuro.toml`) and project scaffolding (`kuro new`).
//
// The manifest is a deliberately small TOML subset: `[section]` headers and
// `key = "string"` pairs, with `#` comments. Anything else is rejected with a line number
// instead of being guessed at.
#pragma once

#include <string>

namespace kuro {

struct Project {
    std::string root;      // directory containing kuro.toml
    std::string manifest;  // path to kuro.toml
    std::string name;
    std::string version;
    std::string entry;     // absolute or root-relative path to the entry file

    std::string entry_path() const;   // root / entry
    std::string target_dir() const;   // root / "target"
};

// Parses manifest text. On failure returns false and sets `error` ("line N: ...").
bool parse_manifest(const std::string& text, Project& out, std::string& error);

// Searches `start` and its parents for kuro.toml. Returns false with an empty `error` if
// none exists, or with a message if one exists but is invalid.
bool find_project(const std::string& start, Project& out, std::string& error);

// Creates `<dir>/kuro.toml`, `<dir>/src/main.kuro`, `<dir>/.gitignore` and `<dir>/README.md`.
// The package name is the final path component of `dir`.
bool create_project(const std::string& dir, std::string& error);

bool valid_package_name(const std::string& name);

} // namespace kuro
