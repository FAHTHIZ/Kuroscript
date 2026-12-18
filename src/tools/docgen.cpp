#include "tools/docgen.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace kuro {
namespace {

std::string stem(const std::string& path) {
    std::string s = path;
    const auto slash = s.find_last_of("/\\");
    if (slash != std::string::npos) s = s.substr(slash + 1);
    const auto dot = s.rfind('.');
    if (dot != std::string::npos && dot > 0) s = s.substr(0, dot);
    return s;
}

std::string anchor(const std::string& text) {
    std::string out;
    for (char ch : text) {
        const unsigned char u = static_cast<unsigned char>(ch);
        if (std::isalnum(u)) out += static_cast<char>(std::tolower(u));
        else if (ch == ' ' || ch == '-' || ch == '_') out += ch == ' ' ? '-' : ch;
    }
    return out;
}

void doc_text(std::ostringstream& o, const std::string& doc) {
    if (doc.empty()) return;
    o << doc;
    if (doc.back() != '\n') o << "\n";
    o << "\n";
}

bool is_private(const SymbolDef& d) { return !d.name.empty() && d.name[0] == '_'; }

std::string escape_html(const std::string& s) {
    std::string out;
    for (char ch : s) {
        switch (ch) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            default: out += ch;
        }
    }
    return out;
}

// Inline Markdown: `code`, **bold**, [text](target). Everything else is escaped text.
std::string inline_html(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size();) {
        if (s[i] == '`') {
            const auto end = s.find('`', i + 1);
            if (end != std::string::npos) {
                out += "<code>" + escape_html(s.substr(i + 1, end - i - 1)) + "</code>";
                i = end + 1;
                continue;
            }
        }
        if (s.compare(i, 2, "**") == 0) {
            const auto end = s.find("**", i + 2);
            if (end != std::string::npos && end > i + 2) {
                out += "<strong>" + inline_html(s.substr(i + 2, end - i - 2)) + "</strong>";
                i = end + 2;
                continue;
            }
        }
        if (s[i] == '[') {
            const auto close = s.find("](", i + 1);
            const auto end = close == std::string::npos ? close : s.find(')', close + 2);
            if (close != std::string::npos && end != std::string::npos) {
                std::string target = s.substr(close + 2, end - close - 2);
                const auto hash = target.find('#');
                const std::string file = target.substr(0, hash);
                if (file.size() > 3 && file.compare(file.size() - 3, 3, ".md") == 0 && file.find("://") == std::string::npos)
                    target = file.substr(0, file.size() - 3) + ".html" + (hash == std::string::npos ? "" : target.substr(hash));
                const bool safe = target.compare(0, 11, "javascript:") != 0;
                out += "<a href=\"" + escape_html(safe ? target : "#") + "\">" + inline_html(s.substr(i + 1, close - i - 1)) + "</a>";
                i = end + 1;
                continue;
            }
        }
        out += escape_html(std::string(1, s[i]));
        ++i;
    }
    return out;
}

constexpr const char* kStyle =
    "body{font-family:system-ui,-apple-system,Segoe UI,sans-serif;max-width:52rem;margin:2rem auto;"
    "padding:0 1rem;line-height:1.55;color:#1f2328;background:#fff}"
    "h1,h2,h3,h4{line-height:1.25;margin-top:1.8em}h2{border-bottom:1px solid #d1d9e0;padding-bottom:.3em}"
    "pre{background:#f6f8fa;padding:.8rem 1rem;border-radius:6px;overflow:auto}"
    "code{font-family:ui-monospace,SFMono-Regular,Menlo,Consolas,monospace;font-size:.92em}"
    ":not(pre)>code{background:#f0f2f4;padding:.1em .35em;border-radius:4px}a{color:#0969da}"
    "nav{font-size:.9em;margin-bottom:1rem}"
    "@media (prefers-color-scheme:dark){body{color:#e6edf3;background:#0d1117}pre{background:#161b22}"
    ":not(pre)>code{background:#262c36}a{color:#4493f8}h2{border-color:#3d444d}}";

std::string page_html(const std::string& title, const std::string& body, bool with_nav) {
    std::string out = "<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n"
                      "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n<title>" +
                      escape_html(title) + "</title>\n<style>" + kStyle + "</style>\n</head>\n<body>\n";
    if (with_nav) out += "<nav><a href=\"index.html\">Index</a></nav>\n";
    return out + body + "</body>\n</html>\n";
}

} // namespace

std::string markdown_to_html(const std::string& markdown, const std::string& title) {
    std::istringstream in(markdown);
    std::string line, body, paragraph;
    bool in_list = false;
    auto flush_paragraph = [&] {
        if (!paragraph.empty()) body += "<p>" + inline_html(paragraph) + "</p>\n";
        paragraph.clear();
    };
    auto close_list = [&] {
        if (in_list) body += "</ul>\n";
        in_list = false;
    };
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.compare(0, 3, "```") == 0) {
            flush_paragraph();
            close_list();
            const std::string lang = line.substr(3);
            std::string code;
            while (std::getline(in, line) && line.compare(0, 3, "```") != 0) code += line + "\n";
            body += "<pre><code" + (lang.empty() ? std::string() : " class=\"language-" + escape_html(lang) + "\"") + ">" +
                    escape_html(code) + "</code></pre>\n";
            continue;
        }
        std::size_t level = 0;
        while (level < line.size() && line[level] == '#') ++level;
        if (level >= 1 && level <= 6 && level < line.size() && line[level] == ' ') {
            flush_paragraph();
            close_list();
            const std::string text = line.substr(level + 1);
            const std::string h = std::to_string(level);
            body += "<h" + h + " id=\"" + escape_html(anchor(text)) + "\">" + inline_html(text) + "</h" + h + ">\n";
            continue;
        }
        if (line.compare(0, 2, "- ") == 0 || line.compare(0, 2, "* ") == 0) {
            flush_paragraph();
            if (!in_list) body += "<ul>\n";
            in_list = true;
            body += "<li>" + inline_html(line.substr(2)) + "</li>\n";
            continue;
        }
        if (line.find_first_not_of(" \t") == std::string::npos) {
            flush_paragraph();
            close_list();
            continue;
        }
        if (in_list && (line[0] == ' ' || line[0] == '\t')) { // continuation of a list item
            body.insert(body.size() - 6, " " + inline_html(line.substr(line.find_first_not_of(" \t"))));
            continue;
        }
        close_list();
        if (!paragraph.empty()) paragraph += ' ';
        paragraph += line;
    }
    flush_paragraph();
    close_list();
    return page_html(title, body, true);
}

std::string docs_index_html(const std::vector<DocPage>& pages, const std::vector<std::string>& files) {
    std::string body = "<h1>API documentation</h1>\n<p>Generated by <code>kuro doc --html</code>.</p>\n<ul>\n";
    for (std::size_t i = 0; i < pages.size() && i < files.size(); ++i)
        body += "<li><a href=\"" + escape_html(files[i]) + "\">" + escape_html(pages[i].name) + "</a> <small>(" +
                escape_html(pages[i].source_path) + ")</small></li>\n";
    body += "</ul>\n";
    return page_html("API documentation", body, false);
}

std::vector<DocPage> generate_docs(const Compilation& c) {
    const Program& P = *c.program;
    std::vector<DocPage> pages;
    for (std::size_t file = 0; file < c.sources.size(); ++file) {
        const int fid = static_cast<int>(file);
        if (is_builtin_source(c, fid)) continue; // the prelude is documented in docs/error-handling.md
        std::vector<int> types, fns, consts;
        for (std::size_t i = 0; i < P.defs.size(); ++i) {
            const SymbolDef& d = P.defs[i];
            if (d.span.file != fid || is_private(d)) continue;
            if (d.kind == SymKind::Struct || d.kind == SymKind::Enum || d.kind == SymKind::Trait) types.push_back(static_cast<int>(i));
            else if (d.kind == SymKind::Function) fns.push_back(static_cast<int>(i));
            else if (d.kind == SymKind::Const) consts.push_back(static_cast<int>(i));
        }
        auto by_line = [&](int a, int b) {
            const Span& x = P.defs[static_cast<std::size_t>(a)].span;
            const Span& y = P.defs[static_cast<std::size_t>(b)].span;
            return x.line != y.line ? x.line < y.line : x.col < y.col;
        };
        std::sort(types.begin(), types.end(), by_line);
        std::sort(fns.begin(), fns.end(), by_line);
        std::sort(consts.begin(), consts.end(), by_line);

        DocPage page;
        page.source_path = c.sources.get(fid).path;
        page.name = stem(page.source_path);
        std::ostringstream o;
        o << "# " << page.name << "\n\n";
        o << "Generated by `kuro doc` from `" << page.name << ".kuro`.\n\n";
        if (types.empty() && fns.empty() && consts.empty()) o << "This file declares nothing public.\n";

        // Table of contents.
        auto toc = [&](const char* title, const std::vector<int>& list) {
            if (list.empty()) return;
            o << "- " << title << ": ";
            for (std::size_t k = 0; k < list.size(); ++k) {
                const std::string& n = P.defs[static_cast<std::size_t>(list[k])].name;
                o << (k ? ", " : "") << "[`" << n << "`](#" << anchor(n) << ")";
            }
            o << "\n";
        };
        toc("Types", types);
        toc("Functions", fns);
        toc("Constants", consts);
        o << "\n";

        auto members = [&](int owner, SymKind kind) {
            std::vector<int> out;
            for (std::size_t i = 0; i < P.defs.size(); ++i)
                if (P.defs[i].owner == owner && P.defs[i].kind == kind && !is_private(P.defs[i]))
                    out.push_back(static_cast<int>(i));
            std::sort(out.begin(), out.end(), by_line);
            return out;
        };

        if (!types.empty()) o << "## Types\n\n";
        for (int t : types) {
            const SymbolDef& d = P.defs[static_cast<std::size_t>(t)];
            o << "### " << d.name << "\n\n```text\n" << d.detail << "\n```\n\n";
            doc_text(o, d.doc);
            const bool is_enum = d.kind == SymKind::Enum;
            const auto parts = members(t, is_enum ? SymKind::Variant : SymKind::Field);
            if (!parts.empty()) {
                o << (is_enum ? "Variants:\n\n" : "Fields:\n\n");
                for (int m : parts) {
                    const SymbolDef& f = P.defs[static_cast<std::size_t>(m)];
                    o << "- `" << f.detail << "`";
                    if (!f.doc.empty()) {
                        std::string one = f.doc;
                        std::replace(one.begin(), one.end(), '\n', ' ');
                        while (!one.empty() && one.back() == ' ') one.pop_back();
                        o << " — " << one;
                    }
                    o << "\n";
                }
                o << "\n";
            }
            for (int m : members(t, SymKind::Method)) {
                const SymbolDef& f = P.defs[static_cast<std::size_t>(m)];
                o << "#### " << d.name << "." << f.name << "\n\n```text\n" << f.detail << "\n```\n\n";
                doc_text(o, f.doc);
            }
        }
        if (!fns.empty()) o << "## Functions\n\n";
        for (int f : fns) {
            const SymbolDef& d = P.defs[static_cast<std::size_t>(f)];
            o << "### " << d.name << "\n\n```text\n" << d.detail << "\n```\n\n";
            doc_text(o, d.doc);
        }
        if (!consts.empty()) o << "## Constants\n\n";
        for (int k : consts) {
            const SymbolDef& d = P.defs[static_cast<std::size_t>(k)];
            o << "### " << d.name << "\n\n```text\n" << d.detail << "\n```\n\n";
            doc_text(o, d.doc);
        }
        page.markdown = o.str();
        while (page.markdown.size() > 1 && page.markdown[page.markdown.size() - 1] == '\n' &&
               page.markdown[page.markdown.size() - 2] == '\n')
            page.markdown.pop_back();
        pages.push_back(std::move(page));
    }
    return pages;
}

} // namespace kuro
