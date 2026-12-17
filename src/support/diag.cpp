#include "support/diag.hpp"

#include <algorithm>

namespace kuro {

std::string SourceManager::line_text(int file, int line) const {
    if (file < 0 || static_cast<std::size_t>(file) >= files_.size() || line <= 0) return {};
    const std::string& text = files_[static_cast<std::size_t>(file)].text;
    int current = 1;
    std::size_t start = 0;
    while (current < line) {
        const auto next = text.find('\n', start);
        if (next == std::string::npos) return {};
        start = next + 1;
        ++current;
    }
    auto end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    std::string result = text.substr(start, end - start);
    if (!result.empty() && result.back() == '\r') result.pop_back();
    return result;
}

void render_diagnostic(std::ostream& out, const SourceManager& sources, const Diagnostic& d, bool color) {
    const char* bold = color ? "\x1b[1m" : "";
    const char* red = color ? "\x1b[31;1m" : "";
    const char* yellow = color ? "\x1b[33;1m" : "";
    const char* cyan = color ? "\x1b[36;1m" : "";
    const char* reset = color ? "\x1b[0m" : "";
    std::string path = "<input>";
    if (d.span.file >= 0 && static_cast<std::size_t>(d.span.file) < sources.size()) path = sources.get(d.span.file).path;
    out << bold << path;
    if (d.span.line > 0) out << ':' << d.span.line << ':' << d.span.col;
    out << ": " << reset;
    const char* kind = d.severity == Severity::Error ? "error" : d.severity == Severity::Warning ? "warning" : "note";
    out << (d.severity == Severity::Error ? red : yellow) << d.phase << ' ' << kind << ": " << reset
        << bold << d.message << reset << '\n';
    if (d.span.line > 0) {
        const std::string line = sources.line_text(d.span.file, d.span.line);
        if (!line.empty()) {
            const std::string number = std::to_string(d.span.line);
            out << ' ' << number << " | " << line << '\n';
            out << ' ' << std::string(number.size(), ' ') << " | ";
            for (int i = 1; i < d.span.col && static_cast<std::size_t>(i - 1) < line.size(); ++i)
                out << (line[static_cast<std::size_t>(i - 1)] == '\t' ? '\t' : ' ');
            out << (d.severity == Severity::Error ? red : yellow)
                << std::string(static_cast<std::size_t>(std::max(1, d.span.len)), '^') << reset << '\n';
        }
    }
    if (!d.help.empty()) out << ' ' << cyan << "help: " << reset << d.help << '\n';
}

void render_all(std::ostream& out, const SourceManager& sources, const DiagnosticBag& bag, bool color) {
    for (const auto& d : bag.items()) render_diagnostic(out, sources, d, color);
}

} // namespace kuro
