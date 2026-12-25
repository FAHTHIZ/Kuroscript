#!/usr/bin/env python3
"""End-to-end test of `kuro lsp`: speaks JSON-RPC over stdio exactly like an editor.

Usage: tests/test_lsp.py <path-to-kuro>
"""
from __future__ import annotations

import json
import pathlib
import subprocess
import sys
import tempfile


class Client:
    def __init__(self, kuro: str) -> None:
        self.p = subprocess.Popen([kuro, "lsp"], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        self.next_id = 0
        self.notifications: list[dict] = []

    def send(self, msg: dict) -> None:
        body = json.dumps(msg).encode()
        assert self.p.stdin
        self.p.stdin.write(b"Content-Length: %d\r\n\r\n" % len(body) + body)
        self.p.stdin.flush()

    def read(self) -> dict:
        assert self.p.stdout
        length = None
        while True:
            line = self.p.stdout.readline()
            if not line:
                raise RuntimeError("server closed the connection")
            line = line.strip()
            if not line:
                break
            if line.lower().startswith(b"content-length:"):
                length = int(line.split(b":")[1])
        assert length is not None
        return json.loads(self.p.stdout.read(length))

    def request(self, method: str, params: dict) -> dict:
        self.next_id += 1
        self.send({"jsonrpc": "2.0", "id": self.next_id, "method": method, "params": params})
        while True:
            m = self.read()
            if m.get("id") == self.next_id:
                return m
            self.notifications.append(m)

    def notify(self, method: str, params: dict) -> None:
        self.send({"jsonrpc": "2.0", "method": method, "params": params})

    def diagnostics(self, uri: str) -> list[dict]:
        while True:
            for i, n in enumerate(self.notifications):
                if n.get("method") == "textDocument/publishDiagnostics" and n["params"]["uri"] == uri:
                    self.notifications.pop(i)
                    return n["params"]["diagnostics"]
            self.notifications.append(self.read())


def require(cond: bool, message: str) -> None:
    if not cond:
        raise AssertionError(message)


def pos(text: str, needle: str, offset: int = 0, nth: int = 0) -> dict:
    idx = -1
    for _ in range(nth + 1):
        idx = text.index(needle, idx + 1)
    idx += offset
    line = text.count("\n", 0, idx)
    col = idx - (text.rfind("\n", 0, idx) + 1)
    return {"line": line, "character": col}


MAIN = '''import "util.kuro"

/// A point on the grid.
struct Point { x: Int, y: Int }

impl Point {
    /// Manhattan length.
    fn norm(self) -> Int { return abs_int(self.x) + abs_int(self.y) }
}

fn scale(p: Point, k: Int) -> Point { return Point { x: p.x * k, y: p.y * k } }

let origin = Point { x: 3, y: -4 }
let big = scale(origin, 2)
print(big.norm())
let unused = 1
let fixed = 2
fixed = 3
'''

UTIL = '''/// Absolute value.
fn abs_int(n: Int) -> Int { if n < 0 { return -n } return n }

fn helper_twice(n: Int) -> Int { return n * 2 }
'''


def main() -> int:
    kuro = str(pathlib.Path(sys.argv[1]).resolve())
    with tempfile.TemporaryDirectory() as d:
        root = pathlib.Path(d)
        (root / "util.kuro").write_text(UTIL, encoding="utf-8")
        main_path = root / "main.kuro"
        main_path.write_text(MAIN, encoding="utf-8")
        uri = main_path.resolve().as_uri()
        util_uri = (root / "util.kuro").resolve().as_uri()

        c = Client(kuro)
        init = c.request("initialize", {"processId": None, "rootUri": root.as_uri(), "capabilities": {}})
        caps = init["result"]["capabilities"]
        for cap in ["hoverProvider", "definitionProvider", "referencesProvider", "renameProvider", "completionProvider",
                    "signatureHelpProvider", "documentSymbolProvider", "documentFormattingProvider", "codeActionProvider",
                    "inlayHintProvider"]:
            require(cap in caps, f"missing capability {cap}")
        c.notify("initialized", {})
        c.notify("textDocument/didOpen", {"textDocument": {"uri": uri, "languageId": "kuro", "version": 1, "text": MAIN}})

        # diagnostics: the assignment to a `let` is an error, `unused` a lint warning
        diags = c.diagnostics(uri)
        msgs = [x["message"] for x in diags]
        require(any("declared with 'let'" in m for m in msgs), f"missing let error: {msgs}")
        require(any(m.startswith("unused variable 'unused'") and x["severity"] == 2 for m, x in zip(msgs, diags)), f"missing lint: {msgs}")

        # Keep the imported source open as well: changes to it must invalidate the importer's
        # semantic snapshot, not just diagnostics for the changed file.
        c.notify("textDocument/didOpen", {"textDocument": {"uri": util_uri, "languageId": "kuro", "version": 1, "text": UTIL}})
        c.diagnostics(uri)  # dependency open also republishes its importer
        c.diagnostics(util_uri)

        # hover shows the semantic signature and the doc comment
        h = c.request("textDocument/hover", {"textDocument": {"uri": uri}, "position": pos(MAIN, "scale(origin", 1)})
        value = h["result"]["contents"]["value"]
        require("fn scale(p: Point, k: Int) -> Point" in value, f"bad hover: {value!r}")
        h = c.request("textDocument/hover", {"textDocument": {"uri": uri}, "position": pos(MAIN, "norm()", 1)})
        require("Manhattan length." in h["result"]["contents"]["value"], f"method hover lacks doc: {h}")
        h = c.request("textDocument/hover", {"textDocument": {"uri": uri}, "position": pos(MAIN, "big.norm", 1)})
        require("let big: Point" in h["result"]["contents"]["value"], f"local hover: {h}")

        # go to definition, across files
        r = c.request("textDocument/definition", {"textDocument": {"uri": uri}, "position": pos(MAIN, "abs_int(self.x", 2)})
        require(r["result"]["uri"] == util_uri and r["result"]["range"]["start"]["line"] == 1, f"bad cross-file definition: {r}")
        r = c.request("textDocument/definition", {"textDocument": {"uri": uri}, "position": pos(MAIN, "p.x * k", 2)})
        require(r["result"]["range"]["start"] == pos(MAIN, "x: Int"), f"field definition: {r}")

        # references to a struct field: declaration, literal fields and accesses
        r = c.request("textDocument/references", {"textDocument": {"uri": uri}, "position": pos(MAIN, "x: Int"),
                                                  "context": {"includeDeclaration": True}})
        require(len(r["result"]) == 5, f"expected 5 references to Point.x, got {len(r['result'])}: {r}")

        # rename a parameter: only its own uses change
        r = c.request("textDocument/rename", {"textDocument": {"uri": uri}, "position": pos(MAIN, "k: Int"), "newName": "factor"})
        edits = r["result"]["changes"][uri]
        require(len(edits) == 3 and all(e["newText"] == "factor" for e in edits), f"bad rename: {edits}")
        r = c.request("textDocument/rename", {"textDocument": {"uri": uri}, "position": pos(MAIN, "k: Int"), "newName": "fn"})
        require("error" in r, "renaming to a keyword must fail")

        # member completion from the receiver's type, even on incomplete code
        incomplete = MAIN + "big.\n"
        c.notify("textDocument/didChange", {"textDocument": {"uri": uri, "version": 2},
                                            "contentChanges": [{"text": incomplete}]})
        c.diagnostics(uri)
        r = c.request("textDocument/completion", {"textDocument": {"uri": uri}, "position": pos(incomplete, "big.\n", 4)})
        labels = {i["label"] for i in r["result"]}
        require({"x", "y", "norm"} <= labels and "print" not in labels, f"bad member completion: {labels}")

        # scope completion: locals, functions, builtins; nothing out of scope
        scoped = MAIN + "let total = 1\nprint(to)\n"
        c.notify("textDocument/didChange", {"textDocument": {"uri": uri, "version": 3},
                                            "contentChanges": [{"text": scoped}]})
        c.diagnostics(uri)
        r = c.request("textDocument/completion", {"textDocument": {"uri": uri}, "position": pos(scoped, "print(to)", 8)})
        labels = {i["label"] for i in r["result"]}
        require({"total", "origin", "scale", "Point", "abs_int", "print"} <= labels, f"bad scope completion: {labels}")
        require("self" not in {i["label"] for i in r["result"] if i["kind"] == 6}, "method locals leaked into completion")

        # import assistance: a name from a sibling file that is not imported yet
        (root / "extra.kuro").write_text("fn tripled(n: Int) -> Int { return n * 3 }\n", encoding="utf-8")
        typed = MAIN + "print(tri)\n"
        c.notify("textDocument/didChange", {"textDocument": {"uri": uri, "version": 4},
                                            "contentChanges": [{"text": typed}]})
        c.diagnostics(uri)
        r = c.request("textDocument/completion", {"textDocument": {"uri": uri}, "position": pos(typed, "print(tri)", 9)})
        auto = [i for i in r["result"] if i["label"] == "tripled"]
        require(auto and auto[0]["additionalTextEdits"][0]["newText"] == 'import "extra.kuro"\n', f"no auto-import: {auto}")

        # signature help with the active parameter
        call = MAIN + "let s2 = scale(origin, \n"
        c.notify("textDocument/didChange", {"textDocument": {"uri": uri, "version": 5},
                                            "contentChanges": [{"text": call}]})
        c.diagnostics(uri)
        r = c.request("textDocument/signatureHelp", {"textDocument": {"uri": uri}, "position": pos(call, "origin, \n", 8)})
        sig = r["result"]
        require(sig["signatures"][0]["label"].startswith("fn scale(") and sig["activeParameter"] == 1, f"bad signature help: {sig}")

        # back to the original text; incremental change replacing one character
        c.notify("textDocument/didChange", {"textDocument": {"uri": uri, "version": 6}, "contentChanges": [{"text": MAIN}]})
        c.diagnostics(uri)
        start = pos(MAIN, "let unused = 1", 13)
        c.notify("textDocument/didChange", {"textDocument": {"uri": uri, "version": 7}, "contentChanges": [
            {"range": {"start": start, "end": {"line": start["line"], "character": start["character"] + 1}}, "text": "5"}]})
        c.diagnostics(uri)
        h = c.request("textDocument/hover", {"textDocument": {"uri": uri}, "position": pos(MAIN, "unused", 1)})
        require("let unused: Int" in h["result"]["contents"]["value"], "incremental sync broke the document")

        # document symbols with children
        # inlay hints: inferred types after unannotated bindings, positioned after the name
        r = c.request("textDocument/inlayHint", {"textDocument": {"uri": uri},
                                                 "range": {"start": {"line": 0, "character": 0}, "end": {"line": 100, "character": 0}}})
        hints = {(h["position"]["line"], h["position"]["character"]): h["label"] for h in r["result"]}
        require(hints.get((pos(MAIN, "origin =")["line"], pos(MAIN, "origin =")["character"] + 6)) == ": Point", f"inlay hints: {r}")
        require(hints.get((pos(MAIN, "big =")["line"], pos(MAIN, "big =")["character"] + 3)) == ": Point", f"inlay hints: {r}")
        require(hints.get((pos(MAIN, "unused =")["line"], pos(MAIN, "unused =")["character"] + 6)) == ": Int", f"inlay hints: {r}")
        r = c.request("textDocument/inlayHint", {"textDocument": {"uri": uri},
                                                 "range": {"start": {"line": 0, "character": 0}, "end": {"line": 2, "character": 0}}})
        require(r["result"] == [], f"inlay hints outside the range: {r}")

        r = c.request("textDocument/documentSymbol", {"textDocument": {"uri": uri}})
        names = {s["name"]: s for s in r["result"]}
        require({"Point", "scale"} <= set(names), f"bad symbols: {list(names)}")
        require({"x", "y", "norm"} <= {k["name"] for k in names["Point"]["children"]}, "struct children missing")

        # quick fixes
        line = pos(MAIN, "fixed = 3")["line"]
        r = c.request("textDocument/codeAction", {"textDocument": {"uri": uri},
                                                  "range": {"start": {"line": line, "character": 0}, "end": {"line": line, "character": 5}},
                                                  "context": {"diagnostics": []}})
        titles = [a["title"] for a in r["result"]]
        require("Declare 'fixed' with 'var'" in titles, f"missing let->var fix: {titles}")
        edit = r["result"][titles.index("Declare 'fixed' with 'var'")]["edit"]["changes"][uri][0]
        require(edit["newText"] == "var" and edit["range"]["start"] == pos(MAIN, "let fixed"), f"bad fix edit: {edit}")
        line = pos(MAIN, "let unused")["line"]
        r = c.request("textDocument/codeAction", {"textDocument": {"uri": uri},
                                                  "range": {"start": {"line": line, "character": 0}, "end": {"line": line, "character": 1}},
                                                  "context": {"diagnostics": []}})
        require(any(a["title"] == "Rename to '_unused'" for a in r["result"]), f"missing unused fix: {r}")

        # formatting returns one whole-document edit
        messy = "let  a=1\nprint( a )\n"
        c.notify("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8}, "contentChanges": [{"text": messy}]})
        c.diagnostics(uri)
        r = c.request("textDocument/formatting", {"textDocument": {"uri": uri}, "options": {"tabSize": 4, "insertSpaces": True}})
        require(r["result"][0]["newText"] == "let a = 1\nprint(a)\n", f"bad formatting: {r}")

        # generics and traits: hover shows bounds, completion lists trait-provided methods
        generic = (
            "/// Things that can describe themselves.\ntrait Describe {\n    fn describe(self) -> String\n}\n"
            "struct Box<T> {\n    value: T\n}\n"
            "impl Describe for Box where T: Describe {\n    fn describe(self) -> String {\n        return self.value.describe()\n    }\n}\n"
            "fn show<T: Describe>(x: T) -> String {\n    return x.describe()\n}\n"
            "fn main() {\n    let b = Box { value: 1 }\n    print(b.value)\n}\n"
        )
        c.notify("textDocument/didChange", {"textDocument": {"uri": uri, "version": 9}, "contentChanges": [{"text": generic}]})
        gd = c.diagnostics(uri)
        require(not [x for x in gd if x["severity"] == 1], f"generic program has errors: {gd}")
        h = c.request("textDocument/hover", {"textDocument": {"uri": uri}, "position": pos(generic, "show<", 1)})
        require("fn show<T: Describe>(x: T) -> String" in h["result"]["contents"]["value"], f"generic hover: {h}")
        h = c.request("textDocument/hover", {"textDocument": {"uri": uri}, "position": pos(generic, "Describe", 1, 2)})
        val = h["result"]["contents"]["value"]
        require("trait Describe" in val and "describe themselves" in val, f"trait hover: {h}")
        h = c.request("textDocument/hover", {"textDocument": {"uri": uri}, "position": pos(generic, "x.describe", 3)})
        require("Describe.describe" in h["result"]["contents"]["value"], f"bound method hover: {h}")
        h = c.request("textDocument/hover", {"textDocument": {"uri": uri}, "position": pos(generic, "let b", 4)})
        require("Box<Int>" in h["result"]["contents"]["value"], f"instance hover: {h}")

        # Restore a document that actually imports util.kuro; the preceding generics test
        # replaces the root text with a standalone example.
        c.notify("textDocument/didChange", {
            "textDocument": {"uri": uri, "version": 10},
            "contentChanges": [{"text": MAIN}],
        })
        c.diagnostics(uri)

        # Editing an imported file must refresh every open importer. A changed signature should
        # immediately surface at the call site in MAIN, then closing the overlay should restore
        # the saved disk version and clear that dependent diagnostic.
        invalid_util = """fn abs_int(n: String) -> Int { return 0 }

fn helper_twice(n: Int) -> Int { return n * 2 }
"""
        c.notify("textDocument/didChange", {
            "textDocument": {"uri": util_uri, "version": 2},
            "contentChanges": [{"text": invalid_util}],
        })
        util_diags = c.diagnostics(util_uri)
        main_diags = c.diagnostics(uri)
        require(not [d for d in util_diags if d["severity"] == 1], f"unexpected errors in changed dependency: {util_diags}")
        require(any("abs_int" in d["message"] or "argument" in d["message"] for d in main_diags),
                f"importer kept stale semantics after dependency edit: {main_diags}")

        c.notify("textDocument/didClose", {"textDocument": {"uri": util_uri}})
        restored = c.diagnostics(uri)
        require(not any("abs_int" in d["message"] or "argument" in d["message"] for d in restored),
                f"closing dependency overlay did not restore the saved import: {restored}")

        # unknown methods get a JSON-RPC error, not a crash
        r = c.request("workspace/unknownThing", {})
        require(r.get("error", {}).get("code") == -32601, f"unknown method: {r}")

        c.request("shutdown", {})
        c.notify("exit", {})
        code = c.p.wait(timeout=10)
        require(code == 0, f"server exit code {code}")
    print("All language server tests passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
