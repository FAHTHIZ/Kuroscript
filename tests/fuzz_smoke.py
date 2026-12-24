#!/usr/bin/env python3
"""Deterministic parser and bytecode-loader fuzz smoke test.

This is not a replacement for coverage-guided fuzzing. It keeps a small,
reproducible adversarial corpus in ordinary CI and asserts that malformed
inputs are rejected or handled without crashing or hanging the compiler.
"""
from __future__ import annotations

import pathlib
import random
import subprocess
import sys
import tempfile

BINARY = pathlib.Path(sys.argv[1]).resolve()
ROOT = pathlib.Path(__file__).resolve().parents[1]
SEED = 0x4B55524F
TIMEOUT_SECONDS = 2.0


def run(*args: str, timeout: float = TIMEOUT_SECONDS) -> subprocess.CompletedProcess[bytes]:
    try:
        result = subprocess.run(
            [str(BINARY), *map(str, args)],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            check=False,
            timeout=timeout,
        )
    except subprocess.TimeoutExpired as exc:
        raise AssertionError(f"compiler hung on {args[0]} input") from exc

    # POSIX reports signal termination as a negative status. Windows NT exception
    # statuses (for example 0xC0000005) are large positive values.
    if result.returncode < 0 or result.returncode >= 0xC0000000:
        raise AssertionError(f"compiler crashed on {args[0]} input (status {result.returncode})")
    return result


def source_cases() -> list[bytes]:
    rng = random.Random(SEED)
    atoms = [
        b"fn", b"let", b"var", b"const", b"if", b"else", b"while", b"for", b"in",
        b"struct", b"enum", b"impl", b"trait", b"match", b"return", b"true", b"null",
        b"Int", b"String", b"print", b"self", b"import", b"test", b"0", b"1.0",
        b"0xff", b"1e999", b"_", b"identifier", b"(", b")", b"[", b"]", b"{", b"}",
        b":", b";", b",", b".", b"=", b"+", b"-", b"*", b"/", b"?", b"!", b"&&",
        b"||", b"\"", b"\\", b"/// doc", b"\n", b"\r\n",
    ]
    cases = [
        b"",
        b"\x00",
        b"\xff\xfe\x80",
        b"fn main( { return [",
        b"let x = \"unterminated",
        b"fn main() { " + b"(" * 256 + b"1" + b")" * 256 + b" }",
    ]
    for _ in range(72):
        count = rng.randint(1, 48)
        cases.append(b" ".join(rng.choice(atoms) for _ in range(count)))
    return cases


def bytecode_cases(valid: bytes) -> list[bytes]:
    rng = random.Random(SEED ^ 0xB17EC0DE)
    cases = [valid[:cut] for cut in (0, 1, 3, 4, 7, 8, 9, len(valid) // 2, len(valid) - 1)]
    cases.append(b"NOPE" + valid[4:])
    cases.append(valid[:4] + (0xFFFFFFFF).to_bytes(4, "little") + valid[8:])
    cases.append(valid[:8] + (0xFFFFFFFF).to_bytes(4, "little") + valid[12:])
    cases.append(valid + b"trailing data")

    for _ in range(72):
        mutated = bytearray(valid)
        # Mutate one to four independent bytes. Some mutations may still describe
        # a valid module; disassembly exercises loading and verification without
        # executing a potentially modified program.
        for _ in range(rng.randint(1, 4)):
            at = rng.randrange(len(mutated))
            mutated[at] ^= 1 << rng.randrange(8)
        cases.append(bytes(mutated))

    for _ in range(16):
        cases.append(rng.randbytes(rng.randint(0, 192)))
    return cases


def main() -> int:
    with tempfile.TemporaryDirectory(prefix="kuro-fuzz-") as temp:
        directory = pathlib.Path(temp)
        source = directory / "fuzz.kuro"
        sources = source_cases()
        for data in sources:
            source.write_bytes(data)
            run("check", str(source))

        valid = directory / "valid.kbc"
        compiled = run("compile", str(ROOT / "examples" / "hello.kuro"), "-o", str(valid))
        if compiled.returncode != 0 or not valid.is_file():
            raise AssertionError("could not create the valid bytecode seed for loader fuzzing")
        base = valid.read_bytes()
        if not base.startswith(b"KURO") or len(base) < 16:
            raise AssertionError("compiler produced an invalid bytecode seed")

        mutant = directory / "mutant.kbc"
        bytecodes = bytecode_cases(base)
        for data in bytecodes:
            mutant.write_bytes(data)
            run("disasm", str(mutant))

    print(f"Fuzz smoke: {len(sources)} source inputs and {len(bytecodes)} bytecode inputs handled without crashes or hangs.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
