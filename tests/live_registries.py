#!/usr/bin/env python3
"""Optional online interoperability suite. All dependency builds run locked and offline."""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--cx", required=True, type=Path)
parser.add_argument("--tmp", required=True, type=Path)
parser.add_argument("--out", required=True, type=Path)
parser.add_argument("--conan-only", action="store_true", help="only exercise Conan remotes and Git indexes")
parser.add_argument("--refresh", action="store_true", help="also check current registry branch heads")
args = parser.parse_args()
cx = args.cx.resolve(strict=True)
args.tmp.mkdir(parents=True, exist_ok=True)

REGISTRIES = [
    ("conan", "conan-io/conan-center-index", "master", "1eef390d2560b2bca4016b430415d213e0a6567c", "magic_enum@0.10.0"),
    ("vcpkg", "microsoft/vcpkg", "master", "9818f30a97c7d9a6e00fc86708cd065773d16ec8", "magic-enum@0.10.0"),
    ("bcr", "bazelbuild/bazel-central-registry", "main", "caf9df1bb904a995c0ebb09ce8314ce4ca69cc63", "magic_enum@0.9.7"),
    ("xmake", "xmake-io/xmake-repo", "master", "074cab0227c7ce37d9a4249674ef0cbb47936183", "magic_enum@v0.9.7"),
]
MAGIC = r"""#include <magic_enum/magic_enum.hpp>
#include <cstdio>
enum class Color {crimson, pink, cobalt};
int main(){
    auto name=magic_enum::enum_name(Color::cobalt);
    std::printf("%.*s\n",int(name.size()),name.data());
    return name=="cobalt" ? 0:1;
}
"""
JSON = r"""#include <nlohmann/json.hpp>
#include <cstdio>
int main(){
    nlohmann::json doc={{"answer",42}};
    std::printf("%s\n",doc.dump().c_str());
    return doc.at("answer")==42 ? 0:1;
}
"""
FMT = r"""#include <fmt/format.h>
#include <fmt/os.h>
#include <cstdio>
int main(){
    auto out = fmt::output_file("test.txt");
    out.print("from os.cc {}", 42);
    std::puts(fmt::format("hello {}",42).c_str());
}
"""
ZLIB = r"""#include <zlib.h>
#include <array>
#include <cstdio>
#include <cstring>
int main() {
    const char message[] = "cx consumes C and C++ dependencies";
    std::array<Bytef, 128> compressed{}, output{};
    uLong len = compressed.size(), n = output.size();
    if (compress2(compressed.data(), &len, reinterpret_cast<const Bytef*>(message),
                  sizeof(message), Z_BEST_COMPRESSION) != Z_OK ||
        uncompress(output.data(), &n, compressed.data(), len) != Z_OK ||
        n != sizeof(message) || std::memcmp(output.data(), message, n) != 0) return 3;
    std::puts(zlibVersion());
    return std::strcmp(zlibVersion(), ZLIB_VERSION) != 0;
}
"""
SPDLOG = r"""#include <spdlog/spdlog.h>
#if !defined(SPDLOG_COMPILED_LIB) || !defined(SPDLOG_FMT_EXTERNAL)
#error expected the external fmt and compiled spdlog interfaces
#endif
int main(){
    spdlog::set_pattern("%v");
    spdlog::info("CX {}",42);
}
"""
report = {"format": "cx-upstream-test/1", "binarySha256": hashlib.sha256(cx.read_bytes()).hexdigest(),
          "runs": [], "passed": False}

def check(condition, message):
    if not condition:
        raise RuntimeError(message)

def execute(directory, *cmd, machine=True):
    line = [str(cx), *cmd]
    if machine:
        line.append("--json")
    result = subprocess.run(line, cwd=directory, capture_output=True, text=True, timeout=420)
    check(result.returncode == 0, f"{line} failed\n{result.stderr[-1500:]}\n{result.stdout[-600:]}")
    return json.loads(result.stdout) if machine else result.stdout.strip()

def exercise(provider, coordinate, source, expected, native=False, git=None):
    with tempfile.TemporaryDirectory(prefix="CX upstream ", dir=args.tmp) as tmp:
        root = Path(tmp)
        (root / "src").mkdir()
        (root / "src/main.cpp").write_text(source)
        text = '[package]\nname = "sample"\n'
        if native:
            text += '[native]\nkind = "app"\nsources = ["src/main.cpp"]\n'
        if provider == "xmake" and source == SPDLOG:
            # The external fmt option lives in Xmake's on_load script.
            text += '[adapters.lib.dependencies]\nfmt = "xmake:fmt@12.1.0"\n'
        (root / "cx.toml").write_text(text)
        alias = provider
        if git:
            url, ref = git
            alias = "vendor"
            registered = execute(root, "registry", "manage", "add", alias, url, "--ref", ref)
            commit = registered["source"]["commit"]
            view = registered["indexes"][alias]
            check(view["mode"] == "archive" and view["documents"] > 0,
                  "upstream Git metadata must not require an extracted checkout")
            check(len(ref) != 40 or commit == ref, "registry ref mismatch")
        locator = alias + ":" + coordinate
        info = execute(root, "add", locator, "--direct", "--as", "lib")
        record = info["upstream"][alias + ":" + coordinate.split("@", 1)[0]]
        check(record["provider"] == provider, "provider mismatch")
        if git:
            check(record["provenance"]["commit"] == commit, "different registry revision during install")
            summary = execute(root, "pkg", "info", locator, "--offline")["package"]
            check(summary["locator"] == record["locator"], "metadata/installation disagreement")
        plan = execute(root, "project", "plan", "--locked", "--offline")
        check(plan["status"] == "planned" and not plan["downloads"], "incomplete local dependency plan")
        answer = execute(root, "run", "--locked", "--offline", machine=False)
        check(answer == expected, "downstream result mismatch")
        tree = execute(root, "pkg", "tree", "--locked", "--offline")
        roots = [edge for edge in tree["edges"] if edge["from"] == "sample"]
        check(len(roots) == 1 and roots[0]["alias"] == "lib", "lost dependency alias")
        entry = tree["packages"][roots[0]["to"]]["registry"]["release"]
        data = {"provider":provider, "requested":coordinate, "selected":record["version"],
                "transport":record["provenance"], "layout":"native" if native else "modules",
                "sourceSha256":entry["source"]["sha256"], "archiveSha256":record["source"]["sha256"],
                "integrity":record["source"]["integrity"],
                "patches":[p["sha256"] for p in record["source"]["patches"]],
                "recipeSha256":record["source"]["recipeSha256"], "lockedOfflineStdout":answer}
        build = record["build"]
        check(build["format"] == "cx-upstream-build/1", "unknown package build description")
        data["build"] = build
        if source == ZLIB:
            check(build["frontend"] == "cmake" and build["target"] == "zlibstatic",
                  "missing automatic zlib static target")
            files = build["interface"]["sources"]
            check(len(files) == 15 and all(item.endswith(".c") for item in files),
                  "wrong C source set")
            check("ZLIB_BUILD" in build["interface"]["compile"]["defines"] and
                  "ZLIB_BUILD" not in build["interface"]["defines"], "leaked build definition")
            base = root / ".cx" / "store" / data["sourceSha256"] / "src" / build.get("directory", "")
            header = "cx-generated/zconf.h"
            check(hashlib.sha256((base / header).read_bytes()).hexdigest() == build["generated"][header],
                  "configured header is missing from provenance")
            check(not (base / "cx-generated/zlib.map.cmakein").exists(), "leaked intermediate file")
            if provider == "bcr":
                check(build["directory"] == "zlib-1.4", "lost BCR overlay prefix")
                check(any(edge["name"] == "package_metadata" and edge["role"] == "build"
                          for edge in record["dependencies"]), "lost metadata-only edge")
        if source == FMT:
            check(build["frontend"] == "cmake" and build["target"] == "fmt", "missing fmt import")
            check(set(build["interface"]["sources"]) == {"src/format.cc", "src/os.cc"},
                  "unexpected fmt implementation sources")
            check((root / "test.txt").read_text() == "from os.cc 42", "missing fmt OS support")
        if "revision" in record:
            data["revision"] = record["revision"]
        if source == SPDLOG:
            transitive = [edge for edge in tree["edges"] if edge["from"] == roots[0]["to"]]
            check(build["frontend"] == "cmake" and "SPDLOG_FMT_EXTERNAL" in build["interface"]["defines"],
                  "spdlog not compiled against its registry dependency")
            fmt_release = "12.2.1" if provider == "vcpkg" else "12.1.0"
            check(len(transitive) == 1 and transitive[0]["to"] == provider+":fmt"
                  and transitive[0]["selected"] == fmt_release, "spdlog fmt mapping was not applied")
            data["dependencies"] = transitive
        report["runs"].append(data)
        print(locator, data["selected"], data["sourceSha256"][:16], answer, flush=True)
        return data

for name, repo, branch, pin, spec in REGISTRIES:
    if args.conan_only and name != "conan":
        continue
    direct = exercise(name, spec, MAGIC, "cobalt", name == "bcr")
    for ref in ([pin,branch] if args.refresh else [pin]):
        via = exercise(name, spec, MAGIC, "cobalt", git=("https://github.com/"+repo+".git",ref))
        for k in ["selected", "sourceSha256", "archiveSha256"]:
            check(direct[k] == via[k], f"{name} differs on {k}")
for native in (True,False):
    exercise("conan","fmt@11.1.4#75a01097797653d3b343c703cdf93086",FMT,"hello 42",native)
exercise("conan","spdlog@1.17.0",SPDLOG,"CX 42")
exercise("conan", "zlib@1.4", ZLIB, "1.4")
if args.conan_only:
    report["passed"] = True
    args.out.write_text(json.dumps(report, ensure_ascii=False, indent=2)+"\n")
    raise SystemExit(0)
for version in ("0.9.7#0", "0.9.7#1"):
    historical = exercise("vcpkg", "magic-enum@"+version, MAGIC, "cobalt")
    check(historical["revision"]["port-version"] == int(version[-1]), "wrong vcpkg revision")
for provider,spec in [("vcpkg","nlohmann-json@3.12.0#2"),("bcr","nlohmann_json@3.12.0")]:
    data = exercise(provider,spec,JSON,'{"answer":42}',provider == "vcpkg")
    check(len(data["patches"]) == 2, "expected both source modifications")
for native in (True, False):
    exercise("bcr","fmt@11.1.4",FMT,"hello 42",native)
exercise("xmake", "fmt@11.1.4", FMT, "hello 42")
ports = exercise("vcpkg", "fmt@12.2.1", FMT, "hello 42", native=True)
check(len(ports["patches"]) == 1, "expected the hashed vcpkg backport")
exercise("bcr", "spdlog@1.17.0", SPDLOG, "CX 42", native=True)
exercise("vcpkg", "spdlog@1.17.0#1", SPDLOG, "CX 42")
exercise("xmake", "spdlog@v1.17.0", SPDLOG, "CX 42")
exercise("vcpkg", "zlib@1.4", ZLIB, "1.4", native=True)
exercise("xmake", "zlib@v1.4", ZLIB, "1.4")
exercise("bcr", "zlib@1.4", ZLIB, "1.4", native=True)
report["passed"] = True
args.out.write_text(json.dumps(report, ensure_ascii=False, indent=2)+"\n")
