# Editor support

`kuro lsp` is a [Language Server Protocol 3.17](https://microsoft.github.io/language-server-protocol/specifications/lsp/3.17/specification/)
server speaking JSON-RPC over stdin/stdout. Every answer comes from the same lexer, parser and
type checker that `kuro check` uses; nothing is a keyword list.

| Feature | Notes |
|---|---|
| Diagnostics | Errors and lints (unused variables, `pub`) published on open/change/save. |
| Hover | Declared type or signature plus the `///` doc comment. |
| Go to definition, references | Across files reached through `import`. |
| Rename | Checks the new name is an identifier and not a keyword. |
| Completion | Locals visible at the cursor, members of the receiver's type after `.`, enum variants and methods after `Type.`, builtins, keywords, and declarations from sibling `.kuro` files (adds the `import`). |
| Signature help | Active parameter tracked through nested calls. |
| Document symbols | Structs/enums with their fields, variants and methods. |
| Formatting | Same engine as `kuro fmt`. |
| Inlay hints | Inferred types after `let`/`var`, `for` and pattern bindings that have no annotation (`let big: Point = ...`). Shown only while the open text type-checks, so a stale analysis never misplaces them. |
| Quick fixes | Rename unused variable to `_x`, change `let` to `var`, add missing import, apply "did you mean". |

## Setup

Any LSP client works. Point it at `kuro lsp` for files ending in `.kuro`.

Neovim (0.11+):

```lua
vim.lsp.config('kuro', { cmd = { 'kuro', 'lsp' }, filetypes = { 'kuro' }, root_markers = { '.git' } })
vim.filetype.add({ extension = { kuro = 'kuro' } })
vim.lsp.enable('kuro')
```

Helix (`languages.toml`):

```toml
[language-server.kuro]
command = "kuro"
args = ["lsp"]

[[language]]
name = "kuro"
scope = "source.kuro"
file-types = ["kuro"]
language-servers = ["kuro"]
```

## Imported-file invalidation

Open documents are compiler overlays shared by the language server's compilation pipeline. When
an open file changes, the server reanalyzes every open document so importers receive fresh
diagnostics and semantic data (hover, completion, definition, references and rename). When an
overlay is closed, the server removes it and reanalyzes remaining documents against the saved
file on disk. A `workspace/didChangeWatchedFiles` notification also triggers a workspace-wide
reanalysis for dependencies changed outside the editor.

This deliberately favors correctness over incremental speed: the server currently recompiles
the open documents rather than maintaining a dependency graph and invalidating only affected
modules. A future workspace index should make that process incremental without allowing stale
semantic snapshots.

## Limitations

- While a file has parse errors, hover/completion use the last version that parsed.
- References and rename only see files in the edited file's import closure; there is no
  workspace-wide index yet.
- No VS Code extension is published yet.
