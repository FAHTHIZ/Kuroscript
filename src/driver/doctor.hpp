// `kuro doctor`: checks that the toolchain, the C++ compiler used by `kuro build` and the
// enclosing project are usable, and says what to do about anything that is not.
#pragma once

#include <string>

namespace kuro {

// Prints one line per check. Returns 1 if any check failed, otherwise 0 (warnings included).
int run_doctor(const std::string& version);

} // namespace kuro
