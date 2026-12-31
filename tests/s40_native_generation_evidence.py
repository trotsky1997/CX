# SPDX-License-Identifier: Apache-2.0
"""Supplement the two-generation verifier with installed SDK and retained product records."""
import ast
from collections import Counter
import hashlib
from pathlib import Path
import re
import struct

from native_bootstrap_evidence import digest, physical_elf, read_json, regular, require


def member_exports(body):
    """Defined global and weak symbols from one selected ELF64 SDK member."""
    offset, = struct.unpack_from("<Q", body, 40)
    stride, count = struct.unpack_from("<HH", body, 58)
    require(offset >= 64 and stride == 64 and offset + count * stride <= len(body),
            "bad SDK member section table")
    sections = list(struct.iter_unpack("<IIQQQQIIQQ", body[offset:offset + count * stride]))
    tables = [section for section in sections if section[1] == 2]  # SHT_SYMTAB
    require(len(tables) == 1 and tables[0][9] == 24 and tables[0][6] < count,
            "missing or invalid SDK symbol table")
    table = tables[0]
    names = sections[table[6]]
    require(names[1] == 3 and names[4] + names[5] <= len(body) and
            table[5] % 24 == 0 and table[4] + table[5] <= len(body), "bad SDK symbol data")
    strings = body[names[4]:names[4] + names[5]]
    symbols = body[table[4]:table[4] + table[5]]
    for start, info, _, section, _, _ in struct.iter_unpack("<IBBHQQ", symbols):
        if section and (info >> 4) in (1, 2):
            end = strings.find(b"\0", start)
            require(section < count and 0 < start < end, "invalid SDK export")
            yield strings[start:end]


def archive_objects(file):
    """Read the Linux minimal SDK's indexed, short-name ELF relocatable archives."""
    require(8 < file.stat().st_size <= 256 * 1024 * 1024, "invalid SDK archive extent")
    data = file.read_bytes()
    require(data[:8] == b"!<arch>\n", "bad SDK archive magic")
    owners = set()
    index = Counter()
    exports = Counter()
    pos, total = 8, 0
    while pos < len(data):
        header = data[pos:pos + 60]
        require(len(header) == 60 and header[58:] == b"`\n" and header[48:58].strip().isdigit(),
                "invalid SDK archive header")
        name = header[:16].rstrip()
        length = int(header[48:58])
        body = data[pos + 60:pos + 60 + length]
        require(length > 0 and len(body) == length, "truncated SDK archive member")
        if pos == 8:
            require(name == b"/" and length >= 4, "missing SDK archive symbol index")
            entries = int.from_bytes(body[:4], "big")
            require(0 < entries <= min(1000000, (length - 4) // 4), "invalid SDK symbol count")
            end = 4 + entries * 4
            names = body[end:].split(b"\0", entries)
            require(len(names) == entries + 1 and names[-1] == b"" and all(names[:-1]),
                    "invalid SDK symbol index strings")
            offsets = struct.iter_unpack(">I", body[4:end])
            index.update((offset, label) for (offset,), label in zip(offsets, names[:-1]))
        else:
            require(re.fullmatch(rb"[A-Za-z0-9_.-]+\.obj/", name) and name not in owners and
                    len(body) >= 64 and body[:7] == b"\x7fELF\x02\x01\x01" and
                    struct.unpack_from("<HHI", body, 16) == (1, 62, 1), "bad SDK object member")
            owners.add(name)
            exports.update((pos, label) for label in member_exports(body))
            total += length
        pos += 60 + length
        if length % 2:
            require(data[pos:pos + 1] == b"\n", "misaligned SDK archive member")
            pos += 1
    require(owners and index == exports, "SDK symbol index does not bind the actual member exports")
    return len(owners), total


def installed(generation, install, manifest):
    driver = regular(generation["installedDriver"], "installed compiler")
    root = driver.parents[1]
    path = root / "share/cxc/sdk.json"
    sysroot = root / "sysroot"
    discovery = install["discovery"]
    selected = install["selectedComponents"]
    require(install["schema"] == "cxc.native-sdk-install.v1" and install["accepted"] is True
            and discovery["schema"] == "cxc.native-sdk-discovery.v1" and discovery["accepted"] is True
            and discovery["root"] == install["root"] == str(root)
            and discovery["manifest"] == str(path)
            and discovery["driver"] == install["driver"] == str(driver) == str(root / "bin/cxc")
            and discovery["sysroot"] == install["sysroot"] == generation["installedSysroot"] == str(sysroot)
            and discovery["installedComponents"] == discovery["selectedComponents"] == selected
            and "core" in selected and len(selected) == len(set(selected)), "invalid SDK selection")
    require(manifest["schema"] == "cxc.sdk.v1" and manifest["frontend"] == "bin/cxc"
            and manifest["sysroot"] == "sysroot" and manifest["host"] == discovery["host"] == "linux"
            and manifest["triple"] == discovery["triple"] == "x86_64-pc-linux-gnu"
            and manifest["profile"] == discovery["profile"] == "native-freestanding-runtime"
            and manifest["version"] == discovery["version"], "wrong SDK manifest")
    files = {}
    for file in root.rglob("*"):
        require(not file.is_symlink(), "SDK contains a symbolic link")
        if file.is_dir():
            continue
        key = file.relative_to(root).as_posix()
        require(regular(file, "SDK member") == file and len(files) < 16384, "invalid SDK file")
        files[key] = file
    listing = manifest["files"]
    require(set(files) == set(listing) | {"share/cxc/sdk.json"} and "share/cxc/sdk.json" not in listing
            and sum(file.stat().st_size for file in files.values()) == install["installedBytes"]
            and discovery["work"]["manifestBytes"] == path.stat().st_size
            and digest(driver) == generation["binarySha256"], "changed SDK inventory, driver or installed bytes")
    physical_elf(driver, 2)
    classified = {"bin/cxc": {"kind": "native-driver"}}
    header_count = archive_count = member_count = 0
    for component in selected:
        core = component == "core"
        label = "" if core else component.removeprefix("freestanding-")
        label = "freestanding" if label == "headers" else label
        prefix = re.sub(r"-(.)", lambda m: m[1].upper(), label)
        directory = sysroot / ("usr/include" if core else "usr/lib/cxc/" + component + "/include")
        report = discovery["components"]["headers" if core else component]
        require(report["available"] is True and report.get("includePath", report.get("path")) == str(directory),
                f"wrong SDK header root for {component}")
        names = [key for key, file in files.items() if file.is_relative_to(directory)]
        size = sum(files[name].stat().st_size for name in names)
        require(0 < len(names) == install[prefix + "HeaderFiles" if prefix else "headerFiles"]
                and 0 < size == install[prefix + "HeaderBytes" if prefix else "headerBytes"]
                and (core or (len(names), size) == (report["headerFiles"], report["headerExtentBytes"])),
                f"wrong SDK header extents for {component}")
        for name in names:
            classified[name] = {"kind": "native-" + (label + "-" if label else "") + "header"}
        header_count += len(names)
        if not core and "archive" not in report:
            continue
        file = Path(install["archive"] if core else report["archive"])
        key = file.relative_to(root).as_posix()
        require(key in files and file.suffix == ".a" and file.is_relative_to(sysroot / "usr/lib")
                and (not core or discovery["components"]["libraries"]["path"] == str(file)),
                f"wrong SDK archive for {component}")
        classified[key] = {"kind": "native-" + (label or "runtime") + "-archive"}
        members, objects = archive_objects(file)
        length = file.stat().st_size
        require(length == install[prefix + "ArchiveBytes" if prefix else "archiveBytes"]
                and members == install[prefix + "ArchiveMembers" if prefix else "archiveMembers"]
                and objects == install[(prefix or "runtime") + "ObjectBytes"]
                and (core or (length, members) == (report["archiveBytes"], report["archiveMembers"])),
                f"wrong SDK archive extents for {component}")
        archive_count += 1
        member_count += members
    require(listing == classified, "incorrect SDK file classification")
    return ({"installedBytes": install["installedBytes"], "files": len(files),
             "manifestEntries": len(classified), "components": len(selected), "headers": header_count,
             "archives": archive_count, "archiveMembers": member_count},
            {key: digest(path) for key, path in files.items()})


def cpp2_fixture(generation):
    # Read the historical S39 fixture as data. Its TemporaryDirectory no
    # longer exists. Do not mistake its observations for retained binaries.
    script = regular(generation["productTests"]["argv"][1], "Cpp2 scalar test")
    values = [node.value.value for node in ast.walk(ast.parse(script.read_bytes()))
              if isinstance(node, ast.Assign) and isinstance(node.value, ast.Constant)
              and any(isinstance(name, ast.Name) and name.id == "valid" for name in node.targets)]
    require(len(values) == 1 and isinstance(values[0], str), "unbound Cpp2 scalar fixture")
    return values[0].encode()


def scalar_observations(generation, records):
    directory = Path(generation["installedDriver"]).parents[2] / "product-tests"
    negatives = {"directive": "unsupported Cpp2 source token", "compound": "unsupported Cpp2 compound token",
                 "out": "expected supported Cpp2 identifier", "partial": "unexpected Cpp2 token",
                 "function-budget": "Cpp2 function budget exceeded",
                 "external-preprocessor": "no external preprocessing or modules"}
    cases = {"compile": 0, "link": 0, "execute": 42, **dict.fromkeys(negatives, 1)}
    require(records.keys() == cases.keys(), "missing or extra Cpp2 observations")
    compile_case = records["compile"]
    facts, deps, summary = (compile_case[key] for key in ("facts", "dependencies", "summary"))
    source = Path(facts["source"])
    fixture = cpp2_fixture(generation)
    require(source.parent.parent == directory and source.parent.name.startswith("cpp2-")
            and source.name == "sample.cpp2" and facts["object"] == str(source.with_suffix(".obj"))
            and facts["schema"] == "cxc.native-cpp2.v1" and facts["scope"] == "native-cpp2-scalar-v1"
            and facts["accepted"] is True and facts["strict"] is True
            and facts["cxxEdition"] == 23 and facts["objectBytes"] > 0
            and (facts["functions"], facts["parameters"], facts["statements"]) == (2, 1, 5)
            and facts["mappedCopiedBytes"] + facts["mappedAnchoredBytes"] + facts["unmappedBytes"]
            == facts["generatedBytes"], "wrong Cpp2 facts")
    item, = deps["inputs"]
    require(deps["schema"] == "cxc.native-tu-dependencies.v1" and deps["complete"] is True
            and deps["accepted"] is True and deps["cacheable"] is True and deps["safety"] == "strict"
            and deps["target"] == "linux-x64" and deps["includeProbes"] == []
            and all(facts[key] == deps[key] for key in ("source", "object", "objectBytes", "cxxEdition"))
            and len(fixture) == facts["sourceBytes"] == deps["inputBytes"] == item["bytes"]
            and item["path"] == str(source) and item["sha256"] == hashlib.sha256(fixture).hexdigest()
            and all(summary[key] is True for key in ("accepted", "validatedABI", "validatedLowIR",
                                                      "validatedMachine", "validatedObject")),
            "invalid Cpp2 recorded source or compilation")
    proof = records["link"]["proof"]
    require(proof["linker"] == "cxclinker" and proof["target"] == "linux-x86_64"
            and proof["sdkSysroot"] == generation["installedSysroot"] and proof["executableBytes"] > 0
            and all(proof[key] is True for key in ("accepted", "validatedInputs", "validatedImage")),
            "invalid Cpp2 recorded link")
    for label, expected in cases.items():
        result = records[label]
        require(result["rc"] == expected and type(result["elapsed_ns"]) is int and result["elapsed_ns"] > 0,
                f"incorrect Cpp2 outcome for {label}")
        out = regular(directory / (label + ".stdout"), "Cpp2 stdout")
        err = regular(directory / (label + ".stderr"), "Cpp2 stderr").read_text()
        require(out.stat().st_size == 0 and (not err if label not in negatives else negatives[label] in err),
                f"unexpected Cpp2 diagnostics for {label}")
        if label in negatives and label != "external-preprocessor":
            require(err == result["message"] and str(source) in err, f"wrong Cpp2 diagnostic for {label}")
    return len(cases)


def material(generation):
    root = Path(generation["installedDriver"]).parents[1]
    return (read_json(generation["install"]["stdout"]), read_json(root / "share/cxc/sdk.json"),
            read_json(root.parent / "product-tests/observations.json"))


def verify_material(receipt):
    inventory, summaries = [], []
    first, second = receipt["generation1"], receipt["generation2"]
    for generation in (first, second):
        install, manifest, observations = material(generation)
        summary, contents = installed(generation, install, manifest)
        summary["retainedCpp2Observations"] = scalar_observations(generation, observations)
        summaries.append(summary)
        inventory.append(contents)
    left, right = inventory
    files = left.keys() | right.keys()
    system = {k for k in files if k.startswith("sysroot/")}
    archives = {k for k in system if k.endswith(".a")}
    objects = [{row["id"]: row["objectSha256"] for row in g["actions"]} for g in (first, second)]
    require(objects[0].keys() == objects[1].keys() and len(objects[0]) == receipt["sourceCount"],
            "incomparable CXC object inventory")
    def same(name):
        return name in left and left[name] == right.get(name)
    # Reproducibility counts describe this pair. Different legal builds
    # can have different bytes without losing their generation identities.
    return {"generations": summaries, "comparedFiles": len(files),
            "identicalFiles": sum(map(same, files)),
            "identicalSysrootFiles": sum(map(same, system)),
            "comparedHeaders": len(system - archives), "identicalHeaders": sum(map(same, system - archives)),
            "comparedArchives": len(archives), "identicalArchives": sum(map(same, archives)),
            "identicalManifest": same("share/cxc/sdk.json"), "identicalDriver": same("bin/cxc"),
            "comparedObjects": len(objects[0]),
            "identicalObjects": sum(value == objects[1][k] for k, value in objects[0].items())}
