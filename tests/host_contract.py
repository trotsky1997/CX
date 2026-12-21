"""Build and probe the self-hosting features without rebuilding either whole repository."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile


def check(ok, why):
    if not ok:
        raise RuntimeError(why)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True, type=Path)
    parser.add_argument("--cxc", required=True, type=Path)
    parser.add_argument("--work", required=True, type=Path)
    args = parser.parse_args()
    cx, cxc = args.cx.resolve(strict=True), args.cxc.resolve(strict=True)
    env = dict(os.environ, CX_CXC=str(cxc), SOURCE_DATE_EPOCH="1797120000")
    env.pop("CX_CXX", None)
    env["PATH"] = str(cxc.parent) + os.pathsep + env["PATH"]

    def run(cwd, *argv, failure=None):
        p = subprocess.run([cx, *argv, "--json"], cwd=cwd, env=env, capture_output=True)
        data = json.loads(p.stdout)
        if failure:
            check(p.returncode and data["error"]["code"] == failure, p.stdout[-1500:])
        else:
            check(p.returncode == 0, (p.stderr + p.stdout)[-1500:])
        return data

    args.work.mkdir(parents=True, exist_ok=True)
    flags = {"-std=c++29", "-fmodules", "-fpattern-matching", "-freflection",
             "-fcontracts", "-fcontract-evaluation-semantic=enforce"}
    products = []
    with tempfile.TemporaryDirectory(dir=args.work) as temp:
        for label in ("a", "path with spaces"):
            root = Path(temp) / label
            root.mkdir()
            (root / "cx.toml").write_text("""[workspace]
default = "probe"
[workspace.members]
probe = "app"
core = "core"
[policy]
default-cpp = 29
allowed-cpp = [29]
""")
            common = """version = "0.1.0"
cpp = 29
[toolchain]
compiler = "cxc"
channel = "preview"
[requires]
reflection = true
contracts = true
proposals = ["P2688R7","P2841R7","P2996R13","P3097R3"]
"""
            for part in ("core", "app"):
                (root / part).mkdir()
            core = root / "core/cx.toml"
            core.write_text('[package]\nname = "core"\n' + common + """[native]
kind = "static"
output = "libcore.a"
sdk-component = "cxc-host-config"
modules = true
reproducible = true
sources = ["core/a.cpp"]
""")
            (root / "app/cx.toml").write_text('[package]\nname = "probe"\n' + common + """[dependencies]
core = "workspace"
[native]
kind = "app"
modules = true
reproducible = true
sources = ["app/main.cpp"]
""")
            (root / "core/a.cpp").write_text("""#include "cppgm_builtin_host_config.h"
static_assert(__cplusplus > 202600L);
int f(int v) { return match (v) { case 0 => 42; case _ => 1; }; }
""")
            (root / "app/main.cpp").write_text("""int f(int);
int main(){return f(0) != 42;}
""")
            build = ["build", "--workspace", "--offline", "--release"]
            report = run(root, *build)
            check(report["compiled"] == 2 and report["cached"] == 0, "not a clean build")
            for unit in report["units"]:
                check(flags <= set(unit["arguments"]) and Path(unit["arguments"][0]).samefile(cxc),
                      "incorrect C++29 compiler or flags")
            products.append({key: hashlib.sha256(Path(output).read_bytes()).hexdigest()
                             for key, output in report["outputs"].items()})
            subprocess.run([report["outputs"]["probe"]], cwd=root, env=env, check=True)
            reused = run(root, *build, "--locked")
            check(reused["cached"] == 2, "repeat should be cached")
            run(root, *build, "--compiler", "gcc", failure="pin")
            saved = core.read_text()
            core.write_text(saved + '\n[native.precompile]\nheaders = ["<string>"]\n')
            modular = run(root, *build)
            unit, = modular["precompiledHeaders"]
            check(unit["kind"] == "header-unit" and unit["consumers"] == 1
                  and Path(unit["binary"]).is_file(), "missing modular C++29 header")
            again = run(root, *build, "--locked")
            check(again["precompiledHeaders"][0]["cached"] and again["compiled"] == 0,
                  "C++29 header unit was not reused")
            subprocess.run([modular["outputs"]["probe"]], cwd=root, env=env, check=True)
            core.write_text(saved + '\n[native.precompile]\nheaders = ["missing.hpp"]\n')
            run(root, *build, failure="precompile")
            core.write_text(saved.replace("cxc-host-config", "cxc-driver"))
            run(root, *build, failure="sdk")
        check(products[0] == products[1], "absolute workspace paths changed the products")
        print(json.dumps({"passed": True, "cpp": 29, "products": products[0]}))


if __name__ == "__main__":
    main()
