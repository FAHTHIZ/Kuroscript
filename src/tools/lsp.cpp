#include "tools/lsp.hpp"

#include "driver/pipeline.hpp"
#include "frontend/lexer.hpp"
#include "frontend/parser.hpp"
#include "support/json.hpp"
#include "tools/format.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace kuro {
namespace {

namespace fs = std::filesystem;
using json::Value;

// ---------------------------------------------------------------- URIs and positions
int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

std::string uri_to_path(const std::string& uri) {
    std::string s = uri.rfind("file://", 0) == 0 ? uri.substr(7) : uri;
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && hexval(s[i + 1]) >= 0 && hexval(s[i + 2]) >= 0) {
            out += static_cast<char>(hexval(s[i + 1]) * 16 + hexval(s[i + 2]));
            i += 2;
        } else {
            out += s[i];
        }
    }
    // file:///C:/dir -> C:/dir on Windows
    if (out.size() > 2 && out[0] == '/' && std::isalpha(static_cast<unsigned char>(out[1])) && out[2] == ':') out.erase(0, 1);
    return out;
}

std::string path_to_uri(const std::string& path) {
    std::string p = fs::path(path).generic_string();
    std::string out = "file://";
    if (!p.empty() && p[0] != '/') out += '/';
    static const char* hex = "0123456789ABCDEF";
    for (unsigned char c : p) {
        if (std::isalnum(c) || c == '/' || c == '-' || c == '_' || c == '.' || c == '~' || c == ':') out += static_cast<char>(c);
        else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
    }
    return out;
}

std::string line_of(const std::string& text, int line1) {
    int line = 1;
    std::size_t start = 0;
    while (line < line1) {
        const std::size_t nl = text.find('\n', start);
        if (nl == std::string::npos) return {};
        start = nl + 1;
        ++line;
    }
    std::size_t end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    std::string s = text.substr(start, end - start);
    if (!s.empty() && s.back() == '\r') s.pop_back();
    return s;
}

int line_count(const std::string& text) { return static_cast<int>(std::count(text.begin(), text.end(), '\n')) + 1; }

// Byte offset within a line -> UTF-16 code units, and back.
int bytes_to_utf16(const std::string& line, int bytes) {
    int units = 0;
    for (int i = 0; i < bytes && i < static_cast<int>(line.size());) {
        const auto c = static_cast<unsigned char>(line[static_cast<std::size_t>(i)]);
        const int n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        units += n == 4 ? 2 : 1;
        i += n;
    }
    if (bytes > static_cast<int>(line.size())) units += bytes - static_cast<int>(line.size());
    return units;
}
int utf16_to_bytes(const std::string& line, int units) {
    int i = 0, u = 0;
    while (u < units && i < static_cast<int>(line.size())) {
        const auto c = static_cast<unsigned char>(line[static_cast<std::size_t>(i)]);
        const int n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        u += n == 4 ? 2 : 1;
        i += n;
    }
    return i;
}

Value position(const std::string& text, int line1, int col1) {
    Value p = Value::object();
    p.set("line", std::max(0, line1 - 1));
    p.set("character", bytes_to_utf16(line_of(text, line1), std::max(0, col1 - 1)));
    return p;
}
Value range(const std::string& text, int line1, int col1, int len) {
    Value r = Value::object();
    r.set("start", position(text, line1, col1));
    r.set("end", position(text, line1, col1 + std::max(0, len)));
    return r;
}

bool is_ident_char(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

bool is_keyword(const std::string& s) {
    static const std::set<std::string> kws = {"let", "var", "const", "fn", "return", "if", "else", "while", "for", "in",
                                              "break", "continue", "struct", "enum", "impl", "match", "true", "false",
                                              "null", "and", "or", "self", "import", "test", "pub"};
    return kws.count(s) > 0;
}

// ---------------------------------------------------------------- documents
struct Document {
    std::string uri, path, text;
    std::unique_ptr<Compilation> semantic; // last compilation whose type check ran
    std::vector<Diagnostic> diagnostics;   // from the latest compilation, root file only
};

struct Location { int line = 0, col = 0; }; // 1-based line, 1-based byte column

bool span_contains(const Span& s, const Location& at) {
    return s.line == at.line && at.col >= s.col && at.col <= s.col + s.len;
}

class Server {
public:
    Server(std::istream& in, std::ostream& out) : in_(in), out_(out) {}

    int run() {
        for (;;) {
            std::string body;
            if (!read_message(body)) return shutdown_ ? 0 : 1;
            Value msg;
            std::string error;
            if (!json::parse(body, msg, error)) { send_error(Value(), -32700, "parse error: " + error); continue; }
            const std::string method = msg.get("method").as_string();
            const bool is_request = msg.has("id");
            if (method == "exit") return shutdown_ ? 0 : 1;
            try {
                Value result;
                if (!dispatch(method, msg.get("params"), result)) {
                    if (is_request) send_error(msg.get("id"), -32601, "method not found: " + method);
                    continue;
                }
                if (is_request) send_result(msg.get("id"), result);
            } catch (const std::exception& e) {
                if (is_request) send_error(msg.get("id"), -32603, std::string("internal error: ") + e.what());
            }
        }
    }

private:
    // ------------------------------------------------------------ transport
    bool read_message(std::string& body) {
        std::size_t length = 0;
        bool have_length = false;
        std::string line;
        for (;;) {
            if (!std::getline(in_, line)) return false;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) break;
            const std::string key = "Content-Length:";
            if (line.size() > key.size() && std::equal(key.begin(), key.end(), line.begin(), [](char a, char b) {
                    return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
                })) {
                length = static_cast<std::size_t>(std::strtoull(line.c_str() + key.size(), nullptr, 10));
                have_length = true;
            }
        }
        if (!have_length || length > (64u << 20)) return false;
        body.assign(length, '\0');
        in_.read(&body[0], static_cast<std::streamsize>(length));
        return static_cast<std::size_t>(in_.gcount()) == length;
    }
    void send(const Value& v) {
        const std::string s = v.dump();
        out_ << "Content-Length: " << s.size() << "\r\n\r\n" << s;
        out_.flush();
    }
    void send_result(const Value& id, Value result) {
        Value m = Value::object();
        m.set("jsonrpc", "2.0");
        m.set("id", id);
        m.set("result", std::move(result));
        send(m);
    }
    void send_error(const Value& id, int code, const std::string& message) {
        Value e = Value::object();
        e.set("code", code);
        e.set("message", message);
        Value m = Value::object();
        m.set("jsonrpc", "2.0");
        m.set("id", id);
        m.set("error", std::move(e));
        send(m);
    }
    void notify(const std::string& method, Value params) {
        Value m = Value::object();
        m.set("jsonrpc", "2.0");
        m.set("method", method);
        m.set("params", std::move(params));
        send(m);
    }

    // ------------------------------------------------------------ dispatch
    bool dispatch(const std::string& method, const Value& params, Value& result) {
        if (method == "initialize") { result = initialize(); return true; }
        if (method == "initialized") return true;
        if (method == "shutdown") { shutdown_ = true; return true; }
        if (method == "textDocument/didOpen") {
            const Value& td = params.get("textDocument");
            open(td.get("uri").as_string(), td.get("text").as_string());
            return true;
        }
        if (method == "textDocument/didChange") {
            const std::string uri = params.get("textDocument").get("uri").as_string();
            auto it = docs_.find(uri);
            if (it == docs_.end()) return true;
            std::string text = it->second.text;
            for (auto& ch : params.get("contentChanges").items()) {
                if (!ch.has("range")) { text = ch.get("text").as_string(); continue; }
                const std::size_t a = offset(text, ch.get("range").get("start"));
                const std::size_t b = offset(text, ch.get("range").get("end"));
                text = text.substr(0, a) + ch.get("text").as_string() + text.substr(std::max(a, b));
            }
            open(uri, text);
            return true;
        }
        if (method == "textDocument/didClose") {
            const std::string uri = params.get("textDocument").get("uri").as_string();
            auto it = docs_.find(uri);
            if (it != docs_.end()) {
                overlays_.erase(it->second.path);
                docs_.erase(it);
                Value p = Value::object();
                p.set("uri", uri);
                p.set("diagnostics", Value::array());
                notify("textDocument/publishDiagnostics", std::move(p));
                // Closing a document removes its in-memory overlay. Recompile every other open
                // document so imports fall back to the saved file on disk.
                reanalyze_open_documents();
            }
            return true;
        }
        if (method == "workspace/didChangeWatchedFiles") {
            // A dependency may have changed on disk without being open in this client. Rebuild
            // semantic snapshots for all open documents so their imported declarations stay fresh.
            reanalyze_open_documents();
            return true;
        }
        if (method == "textDocument/didSave" || method == "$/cancelRequest" || method == "$/setTrace" ||
            method == "workspace/didChangeConfiguration")
            return true;

        Document* doc = nullptr;
        if (params.has("textDocument")) {
            auto it = docs_.find(params.get("textDocument").get("uri").as_string());
            if (it != docs_.end()) doc = &it->second;
        }
        const bool text_request = method.rfind("textDocument/", 0) == 0;
        if (text_request && !doc) { result = Value(); return true; } // unknown document: empty answer
        if (method == "textDocument/hover") { result = hover(*doc, params.get("position")); return true; }
        if (method == "textDocument/definition") { result = definition(*doc, params.get("position")); return true; }
        if (method == "textDocument/references") {
            result = references(*doc, params.get("position"), params.get("context").get("includeDeclaration").as_bool());
            return true;
        }
        if (method == "textDocument/prepareRename") { result = prepare_rename(*doc, params.get("position")); return true; }
        if (method == "textDocument/rename") {
            result = rename(*doc, params.get("position"), params.get("newName").as_string());
            return true;
        }
        if (method == "textDocument/completion") { result = completion(*doc, params.get("position")); return true; }
        if (method == "textDocument/signatureHelp") { result = signature_help(*doc, params.get("position")); return true; }
        if (method == "textDocument/documentSymbol") { result = document_symbols(*doc); return true; }
        if (method == "textDocument/formatting") { result = formatting(*doc); return true; }
        if (method == "textDocument/codeAction") { result = code_actions(*doc, params); return true; }
        if (method == "textDocument/inlayHint") { result = inlay_hints(*doc, params.get("range")); return true; }
        return false;
    }

    Value initialize() {
        Value caps = Value::object();
        Value sync = Value::object();
        sync.set("openClose", true);
        sync.set("change", 2); // incremental
        caps.set("textDocumentSync", std::move(sync));
        caps.set("hoverProvider", true);
        caps.set("definitionProvider", true);
        caps.set("referencesProvider", true);
        Value rename = Value::object();
        rename.set("prepareProvider", true);
        caps.set("renameProvider", std::move(rename));
        Value comp = Value::object();
        Value triggers = Value::array();
        triggers.push(".");
        triggers.push("\"");
        comp.set("triggerCharacters", std::move(triggers));
        caps.set("completionProvider", std::move(comp));
        Value sig = Value::object();
        Value st = Value::array();
        st.push("(");
        st.push(",");
        sig.set("triggerCharacters", std::move(st));
        caps.set("signatureHelpProvider", std::move(sig));
        caps.set("documentSymbolProvider", true);
        caps.set("documentFormattingProvider", true);
        caps.set("inlayHintProvider", true);
        Value ca = Value::object();
        Value kinds = Value::array();
        kinds.push("quickfix");
        ca.set("codeActionKinds", std::move(kinds));
        caps.set("codeActionProvider", std::move(ca));
        Value info = Value::object();
        info.set("name", "kuro-lsp");
        info.set("version", "0.2.0-dev");
        Value r = Value::object();
        r.set("capabilities", std::move(caps));
        r.set("serverInfo", std::move(info));
        return r;
    }

    // ------------------------------------------------------------ analysis
    static std::size_t offset(const std::string& text, const Value& pos) {
        const int line = pos.get("line").as_int();
        std::size_t start = 0;
        for (int l = 0; l < line; ++l) {
            const std::size_t nl = text.find('\n', start);
            if (nl == std::string::npos) return text.size();
            start = nl + 1;
        }
        std::size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        const std::string ln = text.substr(start, end - start);
        return start + static_cast<std::size_t>(utf16_to_bytes(ln, pos.get("character").as_int()));
    }
    static Location location(const std::string& text, const Value& pos) {
        Location l;
        l.line = pos.get("line").as_int() + 1;
        l.col = utf16_to_bytes(line_of(text, l.line), pos.get("character").as_int()) + 1;
        return l;
    }

    static bool type_check_ran(const Compilation& c) {
        for (auto& d : c.diags.items())
            if (d.severity == Severity::Error && (d.phase == "lexer" || d.phase == "parser" || d.phase == "import")) return false;
        return true;
    }

    std::unique_ptr<Compilation> compile(const std::string& path, const std::string& text) {
        auto c = std::make_unique<Compilation>();
        CompileOptions options;
        options.overlays = &overlays_;
        compile_source(*c, path, text, options);
        return c;
    }

    void analyze(Document& d) {
        auto c = compile(d.path, d.text);
        d.diagnostics.clear();
        for (auto& diag : c->diags.items())
            if (diag.span.file == 0) d.diagnostics.push_back(diag);
        // Keep the last semantically valid snapshot while the current text has lexer/parser/import
        // errors. This lets editor features remain useful during incomplete edits.
        if (type_check_ran(*c)) d.semantic = std::move(c);
        publish(d);
    }

    void reanalyze_open_documents() {
        for (auto& [uri, doc] : docs_) {
            (void)uri;
            analyze(doc);
        }
    }

    void open(const std::string& uri, const std::string& text) {
        Document& d = docs_[uri];
        d.uri = uri;
        d.path = uri_to_path(uri);
        d.text = text;
        overlays_[d.path] = text;
        // All open documents share the overlay map. A changed imported file can alter the
        // diagnostics, types, completions, references and rename results of its importers.
        reanalyze_open_documents();
    }

    void publish(const Document& d) {
        Value list = Value::array();
        for (auto& diag : d.diagnostics) {
            Value v = Value::object();
            v.set("range", range(d.text, diag.span.line, diag.span.col, std::max(1, diag.span.len)));
            v.set("severity", diag.severity == Severity::Error ? 1 : diag.severity == Severity::Warning ? 2 : 3);
            v.set("source", "kuro");
            v.set("code", diag.phase);
            v.set("message", diag.help.empty() ? diag.message : diag.message + "\nhelp: " + diag.help);
            list.push(std::move(v));
        }
        Value p = Value::object();
        p.set("uri", d.uri);
        p.set("diagnostics", std::move(list));
        notify("textDocument/publishDiagnostics", std::move(p));
    }

    // Definition index of the symbol at `at` in the root file, or -1.
    static int symbol_at(const Compilation& c, const Location& at) {
        const Program& P = *c.program;
        for (auto& u : P.uses)
            if (u.span.file == 0 && span_contains(u.span, at)) return u.def;
        for (std::size_t i = 0; i < P.defs.size(); ++i)
            if (P.defs[i].span.file == 0 && span_contains(P.defs[i].span, at)) return static_cast<int>(i);
        return -1;
    }

    static std::string text_of(const Compilation& c, int file) { return c.sources.get(file).text; }
    static std::string uri_of(const Compilation& c, int file) {
        std::error_code ec;
        const fs::path p = fs::absolute(fs::path(c.sources.get(file).path), ec);
        return path_to_uri(p.lexically_normal().generic_string());
    }
    Value location_value(const Compilation& c, const Span& s, const Document& doc) const {
        Value loc = Value::object();
        loc.set("uri", s.file == 0 ? doc.uri : uri_of(c, s.file));
        loc.set("range", range(text_of(c, s.file), s.line, s.col, s.len));
        return loc;
    }

    // ------------------------------------------------------------ features
    static const char* kind_word(SymKind k) {
        switch (k) {
            case SymKind::Function: return "function";
            case SymKind::Method: return "method";
            case SymKind::Struct: return "struct";
            case SymKind::Enum: return "enum";
            case SymKind::Variant: return "variant";
            case SymKind::Field: return "field";
            case SymKind::Const: return "constant";
            case SymKind::Local: return "variable";
            case SymKind::Param: return "parameter";
            case SymKind::Trait: return "trait";
            case SymKind::TypeParam: return "type parameter";
        }
        return "symbol";
    }

    Value hover(Document& doc, const Value& pos) {
        if (!doc.semantic) return Value();
        const Location at = location(doc.text, pos);
        const int d = symbol_at(*doc.semantic, at);
        if (d < 0) return Value();
        const SymbolDef& def = doc.semantic->program->defs[static_cast<std::size_t>(d)];
        std::string md = "```kuro\n" + def.detail + "\n```\n" + kind_word(def.kind);
        if (!def.doc.empty()) md += "\n\n" + def.doc;
        Value contents = Value::object();
        contents.set("kind", "markdown");
        contents.set("value", md);
        Value r = Value::object();
        r.set("contents", std::move(contents));
        for (auto& u : doc.semantic->program->uses)
            if (u.span.file == 0 && span_contains(u.span, at)) { r.set("range", range(doc.text, u.span.line, u.span.col, u.span.len)); break; }
        return r;
    }

    Value definition(Document& doc, const Value& pos) {
        if (!doc.semantic) return Value();
        const int d = symbol_at(*doc.semantic, location(doc.text, pos));
        if (d < 0) return Value();
        const Span& def = doc.semantic->program->defs[static_cast<std::size_t>(d)].span;
        if (is_builtin_source(*doc.semantic, def.file)) return Value(); // the prelude has no file to open
        return location_value(*doc.semantic, def, doc);
    }

    std::vector<Span> occurrences(const Compilation& c, int def, bool include_decl) {
        std::vector<Span> out;
        if (include_decl) out.push_back(c.program->defs[static_cast<std::size_t>(def)].span);
        for (auto& u : c.program->uses)
            if (u.def == def) out.push_back(u.span);
        out.erase(std::remove_if(out.begin(), out.end(), [&](const Span& s) { return is_builtin_source(c, s.file); }), out.end());
        std::sort(out.begin(), out.end(), [](const Span& a, const Span& b) {
            return std::tie(a.file, a.line, a.col) < std::tie(b.file, b.line, b.col);
        });
        out.erase(std::unique(out.begin(), out.end(), [](const Span& a, const Span& b) {
                      return a.file == b.file && a.line == b.line && a.col == b.col;
                  }),
                  out.end());
        return out;
    }

    Value references(Document& doc, const Value& pos, bool include_decl) {
        Value list = Value::array();
        if (!doc.semantic) return list;
        const int d = symbol_at(*doc.semantic, location(doc.text, pos));
        if (d < 0) return list;
        for (auto& s : occurrences(*doc.semantic, d, include_decl)) list.push(location_value(*doc.semantic, s, doc));
        return list;
    }

    Value prepare_rename(Document& doc, const Value& pos) {
        if (!doc.semantic) return Value();
        const Location at = location(doc.text, pos);
        const int d = symbol_at(*doc.semantic, at);
        if (d < 0) return Value();
        if (is_builtin_source(*doc.semantic, doc.semantic->program->defs[static_cast<std::size_t>(d)].span.file)) return Value();
        for (auto& s : occurrences(*doc.semantic, d, true))
            if (s.file == 0 && span_contains(s, at)) return range(doc.text, s.line, s.col, s.len);
        return Value();
    }

    Value rename(Document& doc, const Value& pos, const std::string& new_name) {
        if (!doc.semantic) throw std::runtime_error("the file has syntax errors; fix them before renaming");
        const bool valid = !new_name.empty() && (std::isalpha(static_cast<unsigned char>(new_name[0])) || new_name[0] == '_') &&
                           std::all_of(new_name.begin(), new_name.end(), is_ident_char) && !is_keyword(new_name);
        if (!valid) throw std::runtime_error("'" + new_name + "' is not a valid identifier");
        const int d = symbol_at(*doc.semantic, location(doc.text, pos));
        if (d < 0) return Value();
        if (is_builtin_source(*doc.semantic, doc.semantic->program->defs[static_cast<std::size_t>(d)].span.file))
            throw std::runtime_error("built-in prelude declarations cannot be renamed");
        Value changes = Value::object();
        std::map<std::string, Value> by_uri;
        for (auto& s : occurrences(*doc.semantic, d, true)) {
            const std::string uri = s.file == 0 ? doc.uri : uri_of(*doc.semantic, s.file);
            Value edit = Value::object();
            edit.set("range", range(text_of(*doc.semantic, s.file), s.line, s.col, s.len));
            edit.set("newText", new_name);
            if (!by_uri.count(uri)) by_uri[uri] = Value::array();
            by_uri[uri].push(std::move(edit));
        }
        for (auto& [uri, edits] : by_uri) changes.set(uri, edits);
        Value r = Value::object();
        r.set("changes", std::move(changes));
        return r;
    }

    // ------------------------------------------------------------ completion
    static int completion_kind(SymKind k) {
        switch (k) {
            case SymKind::Function: return 3;
            case SymKind::Method: return 2;
            case SymKind::Struct: return 22;
            case SymKind::Enum: return 13;
            case SymKind::Variant: return 20;
            case SymKind::Field: return 5;
            case SymKind::Const: return 21;
            case SymKind::Local: case SymKind::Param: return 6;
            case SymKind::Trait: return 8;
            case SymKind::TypeParam: return 25;
        }
        return 1;
    }
    static Value item(const std::string& label, int kind, const std::string& detail, const std::string& doc = {}) {
        Value v = Value::object();
        v.set("label", label);
        v.set("kind", kind);
        if (!detail.empty()) v.set("detail", detail);
        if (!doc.empty()) {
            Value d = Value::object();
            d.set("kind", "markdown");
            d.set("value", doc);
            v.set("documentation", std::move(d));
        }
        return v;
    }

    static constexpr const char* kPlaceholder = "__kuro_complete__";

    Value completion(Document& doc, const Value& pos) {
        Value items = Value::array();
        const std::size_t cursor = offset(doc.text, pos);
        std::size_t start = cursor;
        while (start > 0 && is_ident_char(doc.text[start - 1])) --start;
        const Location at = location(doc.text, pos);
        const std::string line = line_of(doc.text, at.line);

        // import "<file>": offer .kuro files next to this one
        const std::string before = line.substr(0, static_cast<std::size_t>(std::max(0, at.col - 1)));
        const std::size_t imp = before.find("import \"");
        if (imp != std::string::npos && std::count(before.begin() + static_cast<long>(imp), before.end(), '"') == 1) {
            for (auto& f : sibling_files(doc)) items.push(item(f, 17, "Kuro file"));
            return items;
        }

        // Re-check the current text with a placeholder identifier at the cursor, so that a
        // trailing `.` or a half-typed name still type checks.
        const std::string probe_text = doc.text.substr(0, start) + kPlaceholder + doc.text.substr(cursor);
        std::unique_ptr<Compilation> probe = compile(doc.path, probe_text);
        const Compilation* c = type_check_ran(*probe) ? probe.get() : doc.semantic.get();
        Location probe_at = at;
        probe_at.col = at.col - static_cast<int>(cursor - start);

        const bool member = start > 0 && doc.text[start - 1] == '.';
        if (member) {
            if (!c) return items;
            const Program& P = *c->program;
            for (auto& site : P.member_sites) {
                if (site.span.file != 0 || site.span.line != probe_at.line || site.span.col != probe_at.col || !site.receiver) continue;
                for (auto& m : members_of(P, site.receiver)) items.push(item(m.name, m.is_method ? 2 : 5, m.detail));
                return items;
            }
            // `Type.`: variants and static methods of a struct or enum named before the dot
            std::size_t e = start - 1, b = e;
            while (b > 0 && is_ident_char(doc.text[b - 1])) --b;
            const std::string type_name = doc.text.substr(b, e - b);
            for (std::size_t i = 0; i < P.defs.size(); ++i) {
                const SymbolDef& d = P.defs[i];
                if (d.name != type_name || (d.kind != SymKind::Struct && d.kind != SymKind::Enum && d.kind != SymKind::Trait)) continue;
                for (auto& m : P.defs)
                    if (m.owner == static_cast<int>(i) && (m.kind == SymKind::Variant || m.kind == SymKind::Method))
                        items.push(item(m.name, completion_kind(m.kind), m.detail, m.doc));
                break;
            }
            return items;
        }

        std::set<std::string> seen;
        auto add = [&](Value v) {
            const std::string label = v.get("label").as_string();
            if (label == kPlaceholder || !seen.insert(label).second) return;
            items.push(std::move(v));
        };
        if (c) {
            const Program& P = *c->program;
            const Location here = c == probe.get() ? probe_at : at;
            // locals and parameters in scope, innermost (latest) first
            for (std::size_t i = P.defs.size(); i-- > 0;) {
                const SymbolDef& d = P.defs[i];
                if ((d.kind != SymKind::Local && d.kind != SymKind::Param) || d.span.file != 0) continue;
                const bool after_decl = d.span.line < here.line || (d.span.line == here.line && d.span.col < here.col);
                const bool before_end = d.scope_end.line == 0 || d.scope_end.line > here.line ||
                                        (d.scope_end.line == here.line && d.scope_end.col >= here.col);
                if (after_decl && before_end) add(item(d.name, 6, d.detail));
            }
            for (auto& d : P.defs) {
                if (d.kind == SymKind::Function || d.kind == SymKind::Struct || d.kind == SymKind::Enum || d.kind == SymKind::Const || d.kind == SymKind::Trait)
                    add(item(d.name, completion_kind(d.kind), d.detail, d.doc));
            }
        }
        for (auto& b : builtin_function_list()) add(item(b.name, 3, b.signature, b.doc));
        for (const char* t : {"Int", "Float", "Bool", "String"}) add(item(t, 22, "built-in type"));
        for (const char* k : {"let", "var", "const", "fn", "return", "if", "else", "while", "for", "in", "break", "continue",
                              "struct", "enum", "impl", "match", "true", "false", "null", "and", "or", "self", "import", "test"})
            add(item(k, 14, ""));
        // Names defined in sibling files that this file does not import yet: completing one adds the import.
        const std::string prefix = doc.text.substr(start, cursor - start);
        if (!prefix.empty()) {
            for (auto& [name, file] : sibling_exports(doc)) {
                if (seen.count(name) || name.rfind(prefix, 0) != 0) continue;
                Value v = item(name, 3, "from " + file + " (adds import)");
                Value edits = Value::array();
                edits.push(import_edit(doc, file));
                v.set("additionalTextEdits", std::move(edits));
                add(std::move(v));
            }
        }
        return items;
    }

    std::vector<std::string> sibling_files(const Document& doc) const {
        std::vector<std::string> out;
        std::error_code ec;
        const fs::path dir = fs::path(doc.path).parent_path();
        for (auto it = fs::directory_iterator(dir, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
            if (it->path().extension() != ".kuro") continue;
            if (fs::equivalent(it->path(), fs::path(doc.path), ec)) continue;
            out.push_back(it->path().filename().generic_string());
        }
        std::sort(out.begin(), out.end());
        return out;
    }

    // Top-level declarations of sibling files not already imported: (name, file).
    std::vector<std::pair<std::string, std::string>> sibling_exports(const Document& doc) {
        std::set<std::string> imported;
        {
            DiagnosticBag bag;
            auto m = parse_module(doc.text, 0, bag);
            for (auto& i : m->imports) imported.insert(fs::path(i.path).filename().generic_string());
        }
        std::vector<std::pair<std::string, std::string>> out;
        const fs::path dir = fs::path(doc.path).parent_path();
        for (auto& f : sibling_files(doc)) {
            if (imported.count(f)) continue;
            std::string text;
            const std::string full = (dir / f).generic_string();
            auto ov = overlays_.find(full);
            if (ov != overlays_.end()) text = ov->second;
            else if (!read_text_file(full, text)) continue;
            DiagnosticBag bag;
            auto m = parse_module(text, 0, bag);
            for (auto& fn : m->functions) out.emplace_back(fn->name, f);
            for (auto& s : m->structs) out.emplace_back(s->name, f);
            for (auto& e : m->enums) out.emplace_back(e->name, f);
            for (auto& c : m->consts) out.emplace_back(c->name, f);
        }
        return out;
    }

    // Inserts `import "file"` after the existing imports (or at the top).
    Value import_edit(const Document& doc, const std::string& file) {
        int insert_line = 0;
        DiagnosticBag bag;
        auto m = parse_module(doc.text, 0, bag);
        for (auto& i : m->imports) insert_line = std::max(insert_line, i.span.line);
        Value pos = Value::object();
        pos.set("line", insert_line);
        pos.set("character", 0);
        Value r = Value::object();
        r.set("start", pos);
        r.set("end", pos);
        Value e = Value::object();
        e.set("range", std::move(r));
        e.set("newText", "import \"" + file + "\"\n");
        return e;
    }

    // ------------------------------------------------------------ signature help
    static std::vector<std::string> split_params(const std::string& sig) {
        std::vector<std::string> out;
        const std::size_t open = sig.find('(');
        if (open == std::string::npos) return out;
        int depth = 0;
        std::string cur;
        for (std::size_t i = open + 1; i < sig.size(); ++i) {
            const char ch = sig[i];
            if (ch == '(' || ch == '[' || ch == '{') ++depth;
            if (ch == ')' || ch == ']' || ch == '}') {
                if (depth == 0) break;
                --depth;
            }
            if (ch == ',' && depth == 0) { out.push_back(cur); cur.clear(); continue; }
            cur += ch;
        }
        if (!cur.empty()) out.push_back(cur);
        for (auto& p : out) {
            while (!p.empty() && p.front() == ' ') p.erase(p.begin());
            while (!p.empty() && p.back() == ' ') p.pop_back();
        }
        out.erase(std::remove_if(out.begin(), out.end(), [](const std::string& p) { return p == "self" || p == "var self"; }), out.end());
        return out;
    }

    Value signature_help(Document& doc, const Value& pos) {
        const std::size_t cursor = offset(doc.text, pos);
        // find the unclosed '(' before the cursor, counting top-level commas
        int depth = 0, commas = 0;
        std::size_t open = std::string::npos;
        bool in_string = false;
        for (std::size_t i = cursor; i-- > 0;) {
            const char ch = doc.text[i];
            if (ch == '"' && (i == 0 || doc.text[i - 1] != '\\')) { in_string = !in_string; continue; }
            if (in_string) continue;
            if (ch == ')' || ch == ']' || ch == '}') ++depth;
            else if (ch == '(' || ch == '[' || ch == '{') {
                if (depth == 0) { if (ch == '(') open = i; break; }
                --depth;
            } else if (ch == ',' && depth == 0) {
                ++commas;
            }
        }
        if (open == std::string::npos || open == 0) return Value();
        std::size_t e = open, b = open;
        while (b > 0 && is_ident_char(doc.text[b - 1])) --b;
        if (b == e) return Value();
        const std::string name = doc.text.substr(b, e - b);
        // position of the callee name, as an LSP position
        int line = 1;
        std::size_t ls = 0;
        for (std::size_t i = 0; i < b; ++i)
            if (doc.text[i] == '\n') { ++line; ls = i + 1; }
        Location at{line, static_cast<int>(b - ls) + 1};

        std::string label, documentation;
        if (doc.semantic) {
            const Program& P = *doc.semantic->program;
            const int d = symbol_at(*doc.semantic, at);
            if (d >= 0 && (P.defs[static_cast<std::size_t>(d)].kind == SymKind::Function ||
                           P.defs[static_cast<std::size_t>(d)].kind == SymKind::Method)) {
                label = P.defs[static_cast<std::size_t>(d)].detail;
                documentation = P.defs[static_cast<std::size_t>(d)].doc;
            }
            // the call being typed is usually newer than the last model that type checked
            if (label.empty() && (b == 0 || doc.text[b - 1] != '.')) {
                for (auto& def : P.defs)
                    if (def.kind == SymKind::Function && def.name == name) { label = def.detail; documentation = def.doc; break; }
            }
            if (label.empty() && b > 0 && doc.text[b - 1] == '.') {
                for (auto& site : P.member_sites) {
                    if (site.span.file != 0 || site.span.line != at.line || site.span.col != at.col || !site.receiver) continue;
                    for (auto& m : members_of(P, site.receiver))
                        if (m.name == name && m.is_method) label = name + m.detail.substr(2); // "fn(...)" -> "name(...)"
                }
            }
        }
        if (label.empty())
            for (auto& bf : builtin_function_list())
                if (name == bf.name) { label = bf.signature; documentation = bf.doc; }
        if (label.empty()) return Value();

        Value params = Value::array();
        for (auto& prm : split_params(label)) {
            Value pi = Value::object();
            pi.set("label", prm);
            params.push(std::move(pi));
        }
        const int count = static_cast<int>(params.items().size());
        Value sig = Value::object();
        sig.set("label", label);
        if (!documentation.empty()) sig.set("documentation", documentation);
        sig.set("parameters", std::move(params));
        Value sigs = Value::array();
        sigs.push(std::move(sig));
        Value r = Value::object();
        r.set("signatures", std::move(sigs));
        r.set("activeSignature", 0);
        r.set("activeParameter", count == 0 ? 0 : std::min(commas, count - 1));
        return r;
    }

    // ------------------------------------------------------------ symbols, formatting, fixes
    static int symbol_kind(SymKind k) {
        switch (k) {
            case SymKind::Function: return 12;
            case SymKind::Method: return 6;
            case SymKind::Struct: return 23;
            case SymKind::Enum: return 10;
            case SymKind::Variant: return 22;
            case SymKind::Field: return 8;
            case SymKind::Const: return 14;
            case SymKind::Trait: return 11;
            case SymKind::TypeParam: return 26;
            default: return 13;
        }
    }

    Value document_symbols(Document& doc) {
        Value list = Value::array();
        if (!doc.semantic) return list;
        const Program& P = *doc.semantic->program;
        std::map<int, std::vector<int>> children;
        for (std::size_t i = 0; i < P.defs.size(); ++i)
            if (P.defs[i].owner >= 0) children[P.defs[i].owner].push_back(static_cast<int>(i));
        auto make = [&](int i) {
            const SymbolDef& d = P.defs[static_cast<std::size_t>(i)];
            Value v = Value::object();
            v.set("name", d.name);
            v.set("detail", d.detail);
            v.set("kind", symbol_kind(d.kind));
            const Value r = range(doc.text, d.span.line, d.span.col, d.span.len);
            v.set("range", r);
            v.set("selectionRange", r);
            return v;
        };
        for (std::size_t i = 0; i < P.defs.size(); ++i) {
            const SymbolDef& d = P.defs[i];
            if (d.span.file != 0 || d.owner >= 0) continue;
            if (d.kind == SymKind::Local || d.kind == SymKind::Param) continue;
            Value v = make(static_cast<int>(i));
            Value kids = Value::array();
            for (int k : children[static_cast<int>(i)])
                if (P.defs[static_cast<std::size_t>(k)].span.file == 0) kids.push(make(k));
            v.set("children", std::move(kids));
            list.push(std::move(v));
        }
        return list;
    }

    // Inferred types of `let`/`var`/`for`/pattern bindings written without an annotation, shown
    // after the name (`let big: Point = ...`). Only for a snapshot of the current text, since a
    // stale one would put hints in the wrong places.
    Value inlay_hints(Document& doc, const Value& range_v) {
        Value list = Value::array();
        if (!doc.semantic) return list;
        const Compilation& c = *doc.semantic;
        const std::string& text = c.sources.get(0).text;
        if (text != doc.text) return list;
        int first = 1, last = 1 << 30;
        if (range_v.is_object()) {
            first = range_v.get("start").get("line").as_int() + 1;
            last = range_v.get("end").get("line").as_int() + 1;
        }
        const Program& P = *c.program;
        std::set<std::pair<int, int>> seen; // generic bodies are checked once per instance
        std::vector<std::size_t> line_starts{0};
        for (std::size_t k = 0; k < text.size(); ++k) if (text[k] == '\n') line_starts.push_back(k + 1);
        for (const SymbolDef& d : P.defs) {
            if (d.kind != SymKind::Local || d.span.file != 0 || d.span.line < first || d.span.line > last) continue;
            if (d.name.empty() || d.name == "_" || !seen.insert({d.span.line, d.span.col}).second) continue;
            const std::string prefix = (d.detail.rfind("var ", 0) == 0 ? "var " : "let ") + d.name + ": ";
            if (d.detail.rfind(prefix, 0) != 0) continue;
            const std::string type = d.detail.substr(prefix.size());
            if (type.empty() || type.find("<error>") != std::string::npos) continue;
            if (static_cast<std::size_t>(d.span.line) > line_starts.size()) continue;
            std::size_t at = line_starts[static_cast<std::size_t>(d.span.line - 1)] + static_cast<std::size_t>(d.span.col - 1 + d.span.len);
            if (at > text.size() || text.compare(at - static_cast<std::size_t>(d.span.len), static_cast<std::size_t>(d.span.len), d.name) != 0) continue;
            std::size_t k = at;
            while (k < text.size() && (text[k] == ' ' || text[k] == '\t')) ++k;
            if (k < text.size() && text[k] == ':') continue; // annotated, or a struct pattern's `field: pattern`
            Value h = Value::object();
            h.set("position", position(text, d.span.line, d.span.col + d.span.len));
            h.set("label", ": " + type);
            h.set("kind", 1); // InlayHintKind.Type
            list.push(std::move(h));
        }
        return list;
    }

    Value formatting(Document& doc) {
        const FormatResult r = format_source(doc.text);
        Value edits = Value::array();
        if (!r.ok || r.output == doc.text) return edits;
        Value start = Value::object();
        start.set("line", 0);
        start.set("character", 0);
        Value end = Value::object();
        end.set("line", line_count(doc.text));
        end.set("character", 0);
        Value rg = Value::object();
        rg.set("start", std::move(start));
        rg.set("end", std::move(end));
        Value e = Value::object();
        e.set("range", std::move(rg));
        e.set("newText", r.output);
        edits.push(std::move(e));
        return edits;
    }

    Value fix(const Document& doc, const std::string& title, Value edit, const Diagnostic* diag) {
        Value edits = Value::array();
        edits.push(std::move(edit));
        Value changes = Value::object();
        changes.set(doc.uri, std::move(edits));
        Value we = Value::object();
        we.set("changes", std::move(changes));
        Value a = Value::object();
        a.set("title", title);
        a.set("kind", "quickfix");
        a.set("edit", std::move(we));
        if (diag) {
            Value d = Value::object();
            d.set("range", range(doc.text, diag->span.line, diag->span.col, std::max(1, diag->span.len)));
            d.set("message", diag->message);
            Value ds = Value::array();
            ds.push(std::move(d));
            a.set("diagnostics", std::move(ds));
        }
        return a;
    }
    static Value text_edit(const Value& rg, const std::string& text) {
        Value e = Value::object();
        e.set("range", rg);
        e.set("newText", text);
        return e;
    }
    static std::string quoted(const std::string& msg, std::size_t from = 0) {
        const std::size_t a = msg.find('\'', from);
        if (a == std::string::npos) return {};
        const std::size_t b = msg.find('\'', a + 1);
        return b == std::string::npos ? std::string() : msg.substr(a + 1, b - a - 1);
    }

    Value code_actions(Document& doc, const Value& params) {
        Value actions = Value::array();
        const Value& rg = params.get("range");
        const int first = rg.get("start").get("line").as_int() + 1, last = rg.get("end").get("line").as_int() + 1;
        for (auto& d : doc.diagnostics) {
            if (d.span.line < first || d.span.line > last) continue;
            const std::string name = quoted(d.message);
            if (d.message.rfind("unused variable", 0) == 0 && !name.empty()) {
                actions.push(fix(doc, "Rename to '_" + name + "'", text_edit(range(doc.text, d.span.line, d.span.col, d.span.len), "_" + name), &d));
            } else if (d.message.find("declared with 'let'") != std::string::npos && doc.semantic) {
                // change the declaration's `let` to `var`
                const int def = symbol_at(*doc.semantic, Location{d.span.line, d.span.col});
                if (def < 0) continue;
                const Span ds = doc.semantic->program->defs[static_cast<std::size_t>(def)].span;
                const std::string ln = line_of(doc.text, ds.line);
                const std::size_t kw = ln.rfind("let", static_cast<std::size_t>(std::max(0, ds.col - 1)));
                if (kw == std::string::npos) continue;
                actions.push(fix(doc, "Declare '" + name + "' with 'var'",
                                 text_edit(range(doc.text, ds.line, static_cast<int>(kw) + 1, 3), "var"), &d));
            } else if (d.message.rfind("unknown name", 0) == 0 && !name.empty()) {
                for (auto& [n, file] : sibling_exports(doc))
                    if (n == name) actions.push(fix(doc, "Import \"" + file + "\"", import_edit(doc, file), &d));
                if (d.help.rfind("did you mean '", 0) == 0) {
                    const std::string s = quoted(d.help);
                    if (!s.empty())
                        actions.push(fix(doc, "Change to '" + s + "'", text_edit(range(doc.text, d.span.line, d.span.col, d.span.len), s), &d));
                }
            }
        }
        return actions;
    }

    std::istream& in_;
    std::ostream& out_;
    bool shutdown_ = false;
    std::map<std::string, Document> docs_;
    std::map<std::string, std::string> overlays_;
};

} // namespace

int run_language_server(std::istream& in, std::ostream& out) {
    Server s(in, out);
    return s.run();
}

} // namespace kuro
