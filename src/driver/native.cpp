#include "driver/native.hpp"

#include "backend/cpp_emit.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

namespace kuro {
namespace embedded {
struct File { const char* name; const char* data; std::size_t size; };
extern const File files[];
extern const std::size_t file_count;
} // namespace embedded

namespace {

bool write_file(const std::filesystem::path& p, const std::string& data) {
    std::ofstream out(p, std::ios::binary);
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    return static_cast<bool>(out);
}

std::string quote_arg(const std::string& s) {
#if defined(_WIN32)
    return "\"" + s + "\"";
#else
    std::string r = "'";
    for (char c : s) { if (c == '\'') r += "'\\''"; else r += c; }
    return r + "'";
#endif
}

#if defined(_WIN32)
constexpr const char* kNull = " >NUL 2>&1";
#else
constexpr const char* kNull = " >/dev/null 2>&1";
#endif

std::string find_cxx(const std::string& requested) {
    if (!requested.empty()) return requested;
    if (const char* env = std::getenv("KURO_CXX")) if (*env) return env;
    for (const char* cand : {"c++", "g++", "clang++"}) {
        const std::string probe = std::string(cand) + " --version" + kNull;
        if (std::system(probe.c_str()) == 0) return cand;
    }
    return "";
}

} // namespace

std::string write_native_sources(Compilation& c, const std::string& dir, std::string& error) {
    std::string cpp;
    try {
        cpp = emit_cpp(*c.program, file_names(c));
    } catch (const CppEmitError& e) {
        error = e.what();
        return "";
    }
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) { error = "cannot create '" + dir + "': " + ec.message(); return ""; }
    for (std::size_t i = 0; i < embedded::file_count; ++i) {
        const auto& f = embedded::files[i];
        if (!write_file(std::filesystem::path(dir) / f.name, std::string(f.data, f.size))) {
            error = "cannot write runtime header in '" + dir + "'";
            return "";
        }
    }
    const auto main_path = std::filesystem::path(dir) / "main.cpp";
    if (!write_file(main_path, cpp)) { error = "cannot write '" + main_path.string() + "'"; return ""; }
    return main_path.string();
}

int build_native(Compilation& c, const NativeOptions& o) {
    const std::string cxx = find_cxx(o.cxx);
    if (cxx.empty()) {
        std::cerr << "error: no C++17 compiler found (tried $KURO_CXX, c++, g++, clang++)\n"
                     "help: install GCC or Clang, or set KURO_CXX to a compatible compiler\n";
        return 1;
    }
    const std::filesystem::path out(o.output);
    const std::filesystem::path dir = out.string() + ".kuro-build";
    std::string error;
    const std::string main_cpp = write_native_sources(c, dir.string(), error);
    if (main_cpp.empty()) { std::cerr << "error: " << error << "\n"; return 1; }
    std::string cmd = quote_arg(cxx) + " -std=c++17 " + o.opt + " -o " + quote_arg(out.string()) + " " + quote_arg(main_cpp);
#if !defined(_WIN32)
    cmd += " -pthread";
#endif
#if defined(_WIN32)
    cmd = "\"" + cmd + "\""; // cmd.exe strips one pair of outer quotes
#endif
    const int rc = std::system(cmd.c_str());
    if (rc != 0) {
        std::cerr << "error: the C++ compiler failed (command: " << cmd << ")\n"
                     "note: this is a bug in the KuroScript native backend; the generated code is kept in "
                  << dir.string() << "\n";
        return 1;
    }
    if (!o.keep_cpp) {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
    return 0;
}

} // namespace kuro
