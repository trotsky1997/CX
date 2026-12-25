# SPDX-License-Identifier: Apache-2.0
"""Future source-only CLI test: cxdbg_symbols_cli.py /explicit/already-built/cx.

Writes a fixed tiny ELF/DWARF byte fixture. It never compiles or runs that file.
"""
from __future__ import annotations
import argparse
import json
from pathlib import Path
import struct
import subprocess
import tempfile


def elf_fixture(version=2):
    prologue = bytes([1, 1, 251, 14, 13, 0, 1, 1, 1, 1, 0, 0, 0, 1, 0, 0, 1, 0])
    prologue += b"main.cpp\0\0\0\0\0"
    program = b"\0\x09\x02" + struct.pack("<Q", 0x401000)
    program += b"\x01\x02\x08\x03\x04\x01\x02\x08\0\x01\x01"
    line = struct.pack("<IHI", 6 + len(prologue) + len(program), version, len(prologue)) + prologue + program
    names = b"\0.shstrtab\0.debug_line\0.text\0"
    table, count = 64, 4
    data = table + count * 64
    line_at, text_at = data + len(names), data + len(names) + len(line)
    image = bytearray(text_at + 32)
    image[:16] = b"\x7fELF\x02\x01\x01" + bytes(9)
    struct.pack_into("<HHI", image, 16, 2, 62, 1)
    struct.pack_into("<Q", image, 40, table)
    struct.pack_into("<H", image, 52, 64)
    struct.pack_into("<HHH", image, 58, 64, count, 1)

    def section(index, name, kind, flags, address, offset, size):
        struct.pack_into("<IIQQQQ", image, table + index * 64,
                         names.index(name), kind, flags, address, offset, size)

    section(1, b".shstrtab", 3, 0, 0, data, len(names))
    section(2, b".debug_line", 1, 0, 0, line_at, len(line))
    section(3, b".text", 1, 6, 0x401000, text_at, 32)
    image[data:data + len(names)] = names
    image[line_at:line_at + len(line)] = line
    return bytes(image)


def invoke(binary: Path, root: Path, *options):
    result = subprocess.run([str(binary), "dev", "debug", "symbols", "--root", str(root), "--json", *options],
                            stdin=subprocess.DEVNULL, capture_output=True, timeout=5)
    return result.returncode, json.loads(result.stdout)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("cx", type=Path, help="explicit already-built CX executable")
    parser.add_argument("--cxdbg", type=Path, help="optional already-built standalone CXDBG")
    args = parser.parse_args()
    binary = args.cx.resolve()
    with tempfile.TemporaryDirectory(prefix="cxdbg-symbols-") as directory:
        root = Path(directory).resolve()
        program = root / "owned-image.elf"
        program.write_bytes(elf_fixture())
        # No cx.toml or build products are needed for the early offline route.
        status, report = invoke(binary, root, "--program", str(program))
        assert status == 0 and report["format"] == "cxdbg-symbols/1"
        assert report["addressKind"] == "elf-link-time-virtual-address"
        assert [item["offset"] for item in report["ranges"]] == [0x401000, 0x401008]
        assert report["ranges"][0]["column"] is None
        assert report["capabilities"]["sourceBreakpoints"] is False
        status, report = invoke(binary, root, "--program", str(program), "--source", "main.cpp", "--line", "5")
        assert status == 0 and report["query"]["matches"][0]["offset"] == 0x401008
        status, report = invoke(binary, root, "--program", str(program), "--offset", "0x401007")
        assert status == 0 and report["query"]["matches"][0]["line"] == 1
        status, report = invoke(binary, root, "--program", str(program), "--offset", "0x401010")
        assert status != 0 and not report["query"]["matches"]
        status, report = invoke(binary, root, "--program", str(program), "--source", "main.cpp", "--line", "1", "--column", "1")
        assert status != 0 and "column" in report["query"]["unavailableReason"]
        status, report = invoke(binary, root, "--program", str(root.parent / "outside-program"))
        assert status != 0 and report["issues"][0]["code"] == "outside_workspace"
        unsupported = root / "unsupported-dwarf.elf"
        unsupported.write_bytes(elf_fixture(version=5))
        _, report = invoke(binary, root, "--program", str(unsupported))
        assert report["status"] == "unsupported" and not report["ranges"] and report["issues"]
        if args.cxdbg:
            result = subprocess.run([str(args.cxdbg.resolve()), "symbols", "--root", str(root),
                                     "--program", str(program), "--source", "main.cpp", "--line", "1", "--json"],
                                    stdin=subprocess.DEVNULL, capture_output=True, timeout=5)
            assert result.returncode == 0 and json.loads(result.stdout)["query"]["matches"][0]["offset"] == 0x401000

        # The explicit symbol material root also supplies the optional project log.
        (root / "cx.toml").write_text(
            '[package]\nname = "debug-material-fixture"\n'
            '[logging]\nlevel = "info"\nformat = "json-lines"\n'
            'output = "file"\nfile = "debug-events.log"\n', encoding="utf-8")
        status, report = invoke(binary, root, "--program", str(program))
        assert status == 0 and report["format"] == "cxdbg-symbols/1"
        log = root / "debug-events.log"
        events = [json.loads(line) for line in log.read_text(encoding="utf-8").splitlines()]
        assert len(events) >= 2 and "cxdbg.symbols" in json.dumps(events)
        if args.cxdbg:
            before = len(events)
            result = subprocess.run([str(args.cxdbg.resolve()), "symbols", "--root", str(root),
                                     "--program", str(program), "--json"],
                                    stdin=subprocess.DEVNULL, capture_output=True, timeout=5)
            assert result.returncode == 0 and json.loads(result.stdout)["format"] == "cxdbg-symbols/1"
            events = [json.loads(line) for line in log.read_text(encoding="utf-8").splitlines()]
            assert len(events) >= before + 2


if __name__ == "__main__":
    main()
