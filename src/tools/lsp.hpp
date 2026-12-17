// Language server (LSP 3.17 over stdio): `kuro lsp`.
//
// Every feature is answered from the compiler's own semantic model (symbol definitions,
// uses, member-access sites with receiver types, and per-type member lists recorded by the
// type checker), not from keyword lists or regular expressions.
#pragma once

#include <istream>
#include <ostream>

namespace kuro {

// Serves one client until `exit`. Returns the process exit code required by the protocol
// (0 after `shutdown`, 1 otherwise).
int run_language_server(std::istream& in, std::ostream& out);

} // namespace kuro
