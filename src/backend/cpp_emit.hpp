// Native backend: lowers a checked program to portable C++17, which `kuro build` compiles
// with the system C++ compiler into a native executable (the same strategy as Nim's C
// backend). Generated code links against the header-only runtime in src/runtime/kuro_rt.hpp.
#pragma once

#include "sema/checker.hpp"

#include <stdexcept>
#include <string>
#include <vector>

namespace kuro {

struct CppEmitError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// Returns a complete C++ translation unit. `files` maps file ids to display paths used in
// stack traces. Throws CppEmitError for constructs the native backend cannot represent.
std::string emit_cpp(Program& program, const std::vector<std::string>& files);

} // namespace kuro
