// `kuro build`: native executables through the C++ backend.
#pragma once

#include "driver/pipeline.hpp"

#include <string>

namespace kuro {

struct NativeOptions {
    std::string output;          // executable path
    std::string cxx;             // C++ compiler; empty = $KURO_CXX, then c++, g++, clang++
    std::string opt = "-O2";
    bool keep_cpp = false;       // keep the generated C++ next to the executable
};

// The compiler `kuro build` would use: `requested`, else $KURO_CXX, else the first of c++, g++,
// clang++ that runs. Empty if none is found.
std::string find_cxx(const std::string& requested);

// Writes the generated C++ translation unit and the runtime headers into `dir`.
// Returns the path of the generated .cpp file, or empty on failure (message in `error`).
std::string write_native_sources(Compilation& c, const std::string& dir, std::string& error);

// Compiles a checked program to a native executable. Prints progress errors to stderr.
int build_native(Compilation& c, const NativeOptions& options);

} // namespace kuro
