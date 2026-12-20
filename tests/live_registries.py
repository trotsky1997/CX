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
#include <cstdio>
int main(){std::puts(fmt::format("hello {}",42).c_str());}
"""
SPDLOG = r"""#include <spdlog/spdlog.h>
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
        if source == FMT:
            text += '[adapters.lib]\nsources = ["src/format.cc"]\n'
        if source == SPDLOG:
            text += '[adapters.lib]\ndefines = ["SPDLOG_FMT_EXTERNAL"]\n'
            text += '[adapters.fmt]\nsources = ["src/format.cc"]\n'
        (root / "cx.toml").write_text(text)
        alias = provider
        if git:
            url, ref = git
            alias = "vendor"
            registered = execute(root, "registry", "add", alias, url, "--ref", ref)
            commit = registered["source"]["commit"]
            check(len(ref) != 40 or commit == ref, "registry ref mismatch")
        locator = alias + ":" + coordinate
        info = execute(root, "add", locator, "--direct", "--as", "lib")
        record = info["upstream"][alias + ":" + coordinate.split("@", 1)[0]]
        check(record["provider"] == provider, "provider mismatch")
        if git:
            check(record["provenance"]["commit"] == commit, "different registry revision during install")
            summary = execute(root, "info", locator, "--offline")["package"]
            check(summary["locator"] == record["locator"], "metadata/installation disagreement")
        plan = execute(root, "plan", "--locked", "--offline")
        check(plan["status"] == "planned" and not plan["downloads"], "incomplete local dependency plan")
        answer = execute(root, "run", "--locked", "--offline", machine=False)
        check(answer == expected, "downstream result mismatch")
        tree = execute(root, "tree", "--locked", "--offline")
        roots = [edge for edge in tree["edges"] if edge["from"] == "sample"]
        check(len(roots) == 1 and roots[0]["alias"] == "lib", "lost dependency alias")
        entry = tree["packages"][roots[0]["to"]]["registry"]["release"]
        data = {"provider":provider, "requested":coordinate, "selected":record["version"],
                "transport":record["provenance"], "layout":"native" if native else "modules",
                "sourceSha256":entry["source"]["sha256"], "archiveSha256":record["source"]["sha256"],
                "integrity":record["source"]["integrity"],
                "patches":[p["sha256"] for p in record["source"]["patches"]],
                "recipeSha256":record["source"]["recipeSha256"], "lockedOfflineStdout":answer}
        if "revision" in record:
            data["revision"] = record["revision"]
        if source == SPDLOG:
            transitive = [edge for edge in tree["edges"] if edge["from"] == roots[0]["to"]]
            check(len(transitive) == 1 and transitive[0]["to"] == "conan:fmt"
                  and transitive[0]["selected"] == "12.1.0", "spdlog fmt mapping was not applied")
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
report["passed"] = True
args.out.write_text(json.dumps(report, ensure_ascii=False, indent=2)+"\n")
