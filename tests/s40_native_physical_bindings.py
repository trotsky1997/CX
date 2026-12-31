#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Read back CXC ordinary module and Linux shared allocator evidence.

Use the actual original files. This is a supplementary physical check, not
a replacement for the dual generation and CX self-use gates.
"""
import argparse
from dataclasses import dataclass
import hashlib
import json
import mmap
from pathlib import Path
import re
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from native_bootstrap_evidence import (
    EvidenceError, digest, observe_cx, option, ordinary_module, physical_elf,
    published_path, read_json, regular, require, shared_objects,
)

MAX_BMI = 4 * 1024 * 1024
KINDS = {"type", "alias", "function", "variable", "enumerator", "concept"}
HEAP = {key: "GLIBC_2.2.5" for key in ("malloc", "calloc", "realloc", "free")}
HEAP["aligned_alloc"] = "GLIBC_2.16"


@dataclass
class Unit:
    source: str
    edges: list
    exports: list
    digest: bytes


class Decoder:
    def __init__(self, image):
        require(56 <= len(image) <= MAX_BMI and image[:8] == b"CXOBMI01" and
                hashlib.sha256(image[:-32]).digest() == image[-32:], "bad ordinary BMI or checksum")
        self.data = image[:-32]
        self.pos = 8

    def take(self, count):
        start = self.pos
        self.pos += count
        require(self.pos <= len(self.data), "truncated ordinary BMI")
        return self.data[start:self.pos]

    def word(self):
        return int.from_bytes(self.take(4), "little")

    def field(self):
        length = self.word()
        require(0 < length <= 16384, "invalid BMI field length")
        raw = self.take(length)
        require(not re.search(rb"[\0-\x1f\x7f]", raw), "non-text BMI field")
        return raw.decode("utf-8")

    def graph(self, edition, exceptions, inputs):
        require((self.word(), self.word(), self.word()) == (1, edition, int(exceptions)),
                "BMI target, edition or exception profile differs")
        count = self.word()
        require(0 < count <= 32, "invalid module count")
        units = {}
        needed = set()
        for _ in range(count):
            start = self.pos
            name, source, signature = self.field(), self.field(), self.field()
            require(name not in units and name.split(".")[0] and "__" not in name and
                    not re.fullmatch(r"std[0-9]*", name.split(".")[0]) and
                    all(part not in {"import", "module"} and re.fullmatch(r"[A-Za-z]\w*", part, re.ASCII)
                        for part in name.split(".")), "invalid or duplicate module name")
            require(source in inputs and re.fullmatch("[0-9a-f]{64}", signature),
                    "unrecorded module source or invalid token identity")
            direct = {}
            n = self.word()
            require(n <= 32, "too many direct imports")
            for _ in range(n):
                imported, flag = self.field(), self.take(1)[0]
                require(imported in units and imported not in direct and flag < 2, "invalid BMI edge")
                needed.add(imported)
                direct[imported] = bool(flag)
            exports = []
            n = self.word()
            require(0 < n <= 16384, "invalid BMI export count")
            for _ in range(n):
                item = {key: self.field() for key in ("name", "kind", "type", "file")}
                item.update(line=self.word(), column=self.word())
                require(item["kind"] in KINDS and item["file"] in inputs and item["line"] and item["column"],
                        "invalid BMI export location or kind")
                exports.append(item)
            content = hashlib.sha256(self.data[start:self.pos]).digest()
            units[name] = Unit(source, list(direct.items()), exports, content)
        require(self.pos == len(self.data) and len(needed) + 1 == count, "trailing or unreachable BMI units")
        return units


def read_bmi(path):
    require(56 <= regular(path, "BMI").stat().st_size <= MAX_BMI, "invalid BMI extent")
    return path.read_bytes()


def verify_graph(data, deps, own, imports, exceptions):
    """Compare every represented imported unit, including transitive exports."""
    edition = data["cxxEdition"]
    require(data["scope"] == "native-ordinary-module-v1" and
            type(edition) is int and deps["cxxEdition"] == edition and
            deps["accepted"] is True and deps["complete"] is True and
            all(deps[key] == data[key] for key in ("source", "target", "object", "objectBytes")),
            "module and dependency reports disagree")
    inputs = {item["path"]: item for item in deps["inputs"]}
    require(data["source"] in inputs and len(inputs) == len(deps["inputs"]), "missing or repeated dependency")
    required = {}
    edges = []
    for row in data["imports"]:
        key, raw = row["name"], row["bmi"]
        require(key in imports and raw in inputs and type(row["reexport"]) is bool,
                "unknown, unobserved or malformed direct module import")
        image = imports[key]
        require(len(image) == row["bmiBytes"] == inputs[raw]["bytes"] and
                hashlib.sha256(image).hexdigest() == inputs[raw]["sha256"], "imported BMI bytes differ")
        graph = Decoder(image).graph(edition, exceptions, inputs)
        require(next(reversed(graph)) == key and len(graph[key].exports) == row["exportedNames"],
                "wrong direct provider identity or export count")
        for name, unit in graph.items():
            require(required.setdefault(name, unit.digest) == unit.digest, "conflicting BMI records")
        edges.append((key, row["reexport"]))
    require(len(imports) == len(edges), "duplicate direct module import")
    key = data["module"]
    if not key:
        require(own is None and data["kind"] == "importer" and not data["bmi"] and not data["bmiBytes"]
                and data["exports"] == [] and not data["exportedNames"] and not any(v for _, v in edges),
                "ordinary consumer claims a provider")
        return
    require(own is not None and data["kind"] == "provider" and len(own) == data["bmiBytes"],
            "missing provider BMI")
    graph = Decoder(own).graph(edition, exceptions, inputs)
    require(next(reversed(graph)) == key and key not in required, "wrong provider or cyclic BMI")
    local = graph.pop(key)
    require(local.source == data["source"] and local.edges == edges and
            type(data["exportedNames"]) is int and len(local.exports) == data["exportedNames"] and
            all(type(e["line"]) is int and type(e["column"]) is int for e in data["exports"]) and
            local.exports == data["exports"], "typed exports, source or edges differ from provider BMI")
    require({name: unit.digest for name, unit in graph.items()} == required,
            "transitive BMI records differ from actual imports")


def verify_module(row, providers, *, allow_reused=False):
    checked = providers.copy()
    ordinary_module(row, checked, allow_reused=allow_reused)
    argv = row["argv"]
    if "--module-ordinary" not in argv:
        return
    provider = len(checked) != len(providers)
    facts = option(argv, "--module-facts" if provider else "--module-import-facts")
    data = read_json(published_path(row, facts))
    deps = read_json(row["dependencyFacts"])
    require(physical_elf(regular(row["object"], "module object"), 1) == data["objectBytes"],
            "wrong module object extent")
    bindings = {item["bmi"]: providers[item["name"]] for item in data["imports"]}
    require(sum(path.stat().st_size for path in bindings.values()) <= 2 * MAX_BMI,
            "direct imports exceed the selected limit")
    for item in deps["inputs"]:
        path = bindings.get(item["path"], Path(item["path"]))
        st = path.stat()
        require(path.is_file() and (st.st_dev, st.st_ino, st.st_size) ==
                (item["device"], item["inode"], item["bytes"]) and digest(path) == item["sha256"],
                f"module input identity differs: {path}")
    imported = {item["name"]: read_bmi(bindings[item["bmi"]]) for item in data["imports"]}
    own = read_bmi(checked[data["module"]]) if provider else None
    exceptions = True
    for flag in argv:
        if flag in {"-fexceptions", "-fno-exceptions"}:
            exceptions = flag == "-fexceptions"
    verify_graph(data, deps, own, imported, exceptions)
    providers.update(checked)
    return data, deps, own, imported, exceptions


def read_dynamic(image):
    """Decode the selected ELF64 program headers, including sectionless executables."""
    def unpack(fmt, offset):
        require(0 <= offset <= len(image) - struct.calcsize(fmt), "truncated ELF data")
        return struct.unpack_from(fmt, image, offset)

    require(image[:6] == b"\x7fELF\x02\x01" and unpack("<HH", 16) == (2, 62), "wrong ELF target")
    start, = unpack("<Q", 32)
    stride, count = unpack("<HH", 54)
    require(stride == 56 and 1 <= count <= 256, "bad program header table")
    loads = []
    dynamic = None
    for i in range(count):
        kind, flags, off, vaddr, _, size, _, _ = unpack("<II6Q", start + i * stride)
        require(off + size <= len(image), "unbacked ELF program header")
        if kind == 1:
            loads.append((vaddr, size, off, flags))
        if kind == 2:
            require(dynamic is None and 16 <= size <= 65536 and size % 16 == 0, "bad dynamic table")
            dynamic = (off, size)
    require(dynamic, "missing dynamic section")

    def address(ptr, size, writable=False):
        matches = [base + ptr - start for start, extent, base, flags in loads
                   if start <= ptr and ptr + size <= start + extent and (not writable or flags & 2)]
        require(len(matches) == 1, "ELF virtual address not uniquely file-backed")
        return matches[0]

    tags = {}
    needed = []
    for pos in range(dynamic[0], sum(dynamic), 16):
        tag, val = unpack("<QQ", pos)
        if tag == 0:
            require(pos + 16 == sum(dynamic), "trailing dynamic entries")
            break
        if tag == 1:
            needed.append(val)
        else:
            require(tag not in tags, "duplicate ELF dynamic tag")
            tags[tag] = val
    else:
        raise EvidenceError("unterminated dynamic table")
    require(tags[9] == tags[11] == 24 and tags[8] % 24 == 0 and tags[30] & 8, "unsupported binding layout")
    count = tags[8] // 24
    require(0 < count <= 65535 and 0 < tags[10] <= 16 * 1024 * 1024, "oversized shared table")
    strings = address(tags[5], tags[10])

    def text(index):
        require(0 < index < tags[10], "invalid string index")
        begin = strings + index
        end = image.find(b"\x00", begin, min(begin + 16385, strings + tags[10]))
        require(end > begin, "unterminated or empty ELF string")
        return image[begin:end].decode("utf-8")

    libraries = [text(i) for i in needed]
    version_table = address(tags[0x6ffffff0], 2 * (count + 1))
    ptr = tags[0x6ffffffe]
    groups = tags[0x6fffffff]
    require(0 < groups <= len(libraries), "invalid ELF version group count")
    versions = {}
    for i in range(groups):
        version, n, provider, aux, follow = unpack("<HHIII", address(ptr, 16))
        name = text(provider)
        require(name in libraries and version == 1 and 1 <= n <= count - len(versions) and aux == 16
                and follow == (16 + 16 * n if i + 1 < groups else 0), "invalid ELF requirement")
        for j in range(n):
            _, flags, index, label, step = unpack("<IHHII", address(ptr + aux + j * 16, 16))
            require(not flags and index > 1 and index not in versions and step == (16 if j + 1 < n else 0),
                    "bad ELF version index")
            versions[index] = (name, text(label))
        ptr += follow

    symbols = address(tags[6], 24 * (count + 1))
    relocations = address(tags[7], 24 * count)
    require(unpack("<II", address(tags[4], 8)) == (1, count + 1), "wrong dynamic symbol count")
    imports = []
    slots = set()
    names = set()
    for i in range(1, count + 1):
        index, info, other, section, value, size = unpack("<IBBHQQ", symbols + i * 24)
        slot, reloc, addend = unpack("<QQq", relocations + (i - 1) * 24)
        name = text(index)
        require(info == 0x12 and other == section == value == size == 0 and name not in names
                and slot not in slots and slot % 8 == 0 and reloc == (i << 32) | 6 and not addend,
                "bad or repeated ELF dynamic import")
        address(slot, 8, writable=True)
        slots.add(slot)
        names.add(name)
        version, = unpack("<H", version_table + i * 2)
        require(version == 1 or version in versions, "missing ELF import version")
        imports.append((name, *versions.get(version, (None, ""))))
    return libraries, text(tags[15]) if 15 in tags else "", imports


def verify_dynamic(proof, dynamic):
    needed, search, symbols = dynamic
    require(needed == [lib["soname"] for lib in proof["sharedLibraries"]] and
            proof["sharedRuntimePath"] == search and len(symbols) == len(proof["sharedImports"]),
            "selected shared libraries or import count differ from executable")
    require(proof["runtimeMappedAllocation"] is False, "shared run claims standalone mapped heap")
    require({"__libc_start_main", "exit", "malloc", "free"} <= {s[0] for s in symbols},
            "missing CX system startup or allocator")
    for row, (name, provider, version) in zip(proof["sharedImports"], symbols):
        owner = row["provider"]
        require(type(owner) is int and 0 <= owner < len(needed) and
                (row["name"], row["version"]) == (name, version) and
                (provider is None or needed[owner] == provider), "versioned import differs from executable")
        if name in HEAP:
            require(provider == "libc.so.6" and HEAP[name] == version, "wrong allocation ABI")
        elif name in {"__libc_start_main", "exit", "fork"}:
            require(provider == "libc.so.6", "wrong system process provider")


def verify_shared(argv, proof, image):
    require(shared_objects(argv, proof), "CX selected shared runtime required")
    require(proof["accepted"] is True and proof["validatedInputs"] is True and
            proof["validatedImage"] is True and proof["target"] == "linux-x86_64" and
            proof["executableBytes"] == physical_elf(regular(image, "CX product"), 2),
            "wrong Native image or unverified link")
    with Path(image).open("rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as data:
        decoded = read_dynamic(data)
    verify_dynamic(proof, decoded)
    return proof, decoded


def probe_rows(directory):
    for action in read_json(directory / "inventory.json")["actions"]:
        if not action["provides"] and not action["imports"]:
            continue
        name = str(action["index"]).zfill(4) + "-" + Path(action["source"]).name
        item = directory / "actions" / name
        obj = item / "unit.o"
        yield {"source": action["source"], "argv": read_json(item / "compile.json"),
               "object": str(obj), "objectBytes": physical_elf(obj, 1),
               "dependencyFacts": str(item / "dependencies.json")}


def audit(rows=(), link=None):
    providers = {}
    modules = []
    for row in rows:
        result = verify_module(row, providers)
        if result:
            modules.append(result)
    shared = None
    if link:
        facts = read_json(link["facts"])
        require(facts["schema"] == "cxc.native-link-facts.v1" and
                published_path(link, option(link["argv"], "-o")) == Path(link["output"]) and
                published_path(link, option(link["argv"], "--link-facts")) == Path(link["facts"]),
                "wrong physical shared link outputs")
        shared = verify_shared(link["argv"], facts["proof"], link["output"])
    return modules, shared


def options():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--receipt", type=Path, help="CX v2 receipt after a complete ordinary build")
    parser.add_argument("--modules", type=Path, help="independent Native CX action probe directory")
    parser.add_argument("--link-argv", type=Path, help="original JSON link argv with direct outputs")
    return parser


def collect(args):
    if args.receipt:
        require(not args.modules and not args.link_argv, "receipt and isolated evidence cannot be combined")
        receipt = read_json(args.receipt.resolve(strict=True))
        require(receipt["stage"] == "S40" and observe_cx(receipt)["accepted"],
                "expected completed ordinary CX receipt")
        closure = receipt["nativeClosure"]
        modules, shared = audit(closure["attempts"], closure["link"])
    else:
        require(args.modules or args.link_argv, "choose actual module or shared executable evidence")
        link = None
        if args.link_argv:
            argv = read_json(args.link_argv.resolve(strict=True))
            link = {"argv": argv, "output": option(argv, "-o"), "facts": option(argv, "--link-facts")}
        rows = probe_rows(args.modules.resolve(strict=True)) if args.modules else []
        modules, shared = audit(rows, link)
    if args.modules or args.receipt:
        require(modules and any(item[3] for item in modules), "no real ordinary import graph")
    return modules, shared


if __name__ == "__main__":
    args = options().parse_args()
    modules, shared = collect(args)
    print(json.dumps({"modules": len(modules), "imports": sum(len(item[3]) for item in modules),
                      "sharedFunctions": len(shared[1][2]) if shared else 0,
                      "source": "ordinary-cx-receipt" if args.receipt else "isolated-actions"}))
