// Source management and diagnostics shared by every compiler stage.
#pragma once

#include <cstdint>
#include <ostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace kuro {

// A half-open range of bytes on a single line. Lines and columns are 1-based;
// columns count bytes (UTF-8 aware tooling converts at the LSP boundary).
struct Span {
    int file = 0;
    int line = 0;
    int col = 0;
    int len = 0;
};

struct SourceFile {
    std::string path;
    std::string text;
};

class SourceManager {
public:
    int add(std::string path, std::string text) {
        files_.push_back({std::move(path), std::move(text)});
        return static_cast<int>(files_.size()) - 1;
    }
    const SourceFile& get(int id) const { return files_.at(static_cast<std::size_t>(id)); }
    int find(const std::string& path) const {
        for (std::size_t i = 0; i < files_.size(); ++i)
            if (files_[i].path == path) return static_cast<int>(i);
        return -1;
    }
    std::size_t size() const { return files_.size(); }
    std::string line_text(int file, int line) const;

private:
    std::vector<SourceFile> files_;
};

enum class Severity { Error, Warning, Note };

struct Diagnostic {
    Severity severity = Severity::Error;
    std::string phase;   // lexer, parser, type, runtime, ...
    Span span;
    std::string message;
    std::string help;    // optional actionable suggestion
};

// Collects diagnostics; stages keep going after errors where they can recover.
class DiagnosticBag {
public:
    void error(std::string phase, Span span, std::string message, std::string help = {}) {
        items_.push_back({Severity::Error, std::move(phase), span, std::move(message), std::move(help)});
        ++errors_;
    }
    void warning(std::string phase, Span span, std::string message, std::string help = {}) {
        items_.push_back({Severity::Warning, std::move(phase), span, std::move(message), std::move(help)});
    }
    bool has_errors() const { return errors_ > 0; }
    std::size_t error_count() const { return errors_; }
    const std::vector<Diagnostic>& items() const { return items_; }
    void clear() { items_.clear(); errors_ = 0; }

private:
    std::vector<Diagnostic> items_;
    std::size_t errors_ = 0;
};

// Renders "file:line:col: phase error: message" followed by the source line and caret.
void render_diagnostic(std::ostream& out, const SourceManager& sources, const Diagnostic& d, bool color = false);
void render_all(std::ostream& out, const SourceManager& sources, const DiagnosticBag& bag, bool color = false);

// Thrown only for unrecoverable failures (I/O, internal limits).
class FatalError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

} // namespace kuro
