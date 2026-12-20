"""Generate a CX workspace for a trusted, pinned cppgm checkout.

The only Make operation reads the upstream list when importing. Neither make
nor its object directory participates in a CX build or rebuild.
"""

import argparse
import json
from pathlib import Path
import subprocess
import tomllib


def toml_value(value):
    if isinstance(value, dict):
        return "{ " + ", ".join(json.dumps(k) + " = " + toml_value(v) for k, v in value.items()) + " }"
    if isinstance(value, list):
        return "[" + ", ".join(toml_value(v) for v in value) + "]"
    return json.dumps(value, ensure_ascii=False)


def manifest(path, data):
    lines = []

    def table(obj, prefix):
        if prefix:
            if lines:
                lines.append("")
            lines.append("[" + ".".join(prefix) + "]")
        for key, value in obj.items():
            if isinstance(value, dict):
                continue
            if isinstance(value, list) and len(value) > 8:
                lines.append(key + " = [")
                lines.extend("    " + toml_value(item) + "," for item in value)
                lines.append("]")
            else:
                lines.append(key + " = " + toml_value(value))
        for key, value in obj.items():
            if isinstance(value, dict):
                name = key if key.replace("-", "").replace("_", "").isalnum() else json.dumps(key)
                table(value, prefix + [name])

    table(data, [])
    rendered = "\n".join(lines) + "\n"
    if tomllib.loads(rendered) != data:
        raise ValueError("incorrect TOML serialization")
    path.write_text(rendered, encoding="utf-8")


def overlay(root, precompile=False):
    dev = root / "dev"
    file = root / "cx.toml"
    if file.exists() or file.is_symlink() or (root / "cx-members").exists():
        raise ValueError("use a new copy without existing CX configuration")
    makefile = """
include frontend_source_sets.mk
$(info runner=$(FRONTEND_TEST_RUNNER_SOURCE_ID))
$(foreach T,$(FRONTEND_SOURCE_SET_TARGETS),$(info $(T)=$(FRONTEND_OBJ_BASENAMES_$(T))))
cxPrint: ; @:
"""
    proc = subprocess.run(
        ["make", "-rR", "--no-print-directory", "-f", "-", "cxPrint"],
        cwd=dev,
        input=makefile,
        text=True,
        capture_output=True,
        check=True,
    )
    lines = dict(line.split("=", 1) for line in proc.stdout.strip().splitlines())
    runner = "dev/src/" + lines.pop("runner") + ".cpp"
    members = {t: "cx-members/" + t for t in lines}
    assert "cppgm" in members and len(members) == 9
    manifest(file, {"workspace": {"default": "cppgm", "members": members}})
    all_sources = set()
    for target, sources in lines.items():
        entry = "dev/" + target + ".cpp"
        files = [entry] + ["dev/src/" + s + ".cpp" for s in sources.split()] + [runner]
        if len(set(files)) != len(files) or not all((root / f).is_file() for f in files):
            raise ValueError("unresolved or duplicate sources for " + target)
        all_sources.update(files)
        output = root / members[target]
        output.mkdir(parents=True)
        cfg = {
            "kind": "app",
            "output": target,
            "directory": "dev",
            "gnu": True,
            "common": {"flags": ["-Wall", "-O3", "-fno-strict-aliasing"], "includes": ["dev/src"]},
            "sources": files,
            "link": ["-O3", "-fno-strict-aliasing"],
            "per-file": {
                entry: {"defines": ["main=test_runner_real_main"]},
                runner: {"defines": ["TEST_RUNNER_ENABLE"]},
            },
            "generate-header": {
                "program": "perl",
                "cache": True,
                "script": "dev/gen_builtin_host_config.pl",
                "environment": {"CPPGM_BUILD_HOST_CXX": "g++", "CPPGM_STDLIB_FLAGS": ""},
                "output": "cppgm_builtin_host_config.h",
            },
        }
        if precompile:
            # Only opt in for groups with a large, repeated dependency closure.
            # A file belongs to exactly one group and entry points keep their own flags.
            groups = []
            for folders, headers in (
                (("sema",), ["dev/src/sema/analyzer.h"]),
                (("lower",), ["dev/src/lower/function_lowering.h"]),
                (("wasm", "aarch64", "machine"), ["dev/src/lowir/program.h", "dev/src/ir_symbol_model.h"]),
                (("opt",), ["dev/src/opt/passes.h", "dev/src/lowir/program.h"]),
            ):
                consumers = [
                    f
                    for f in files
                    if f not in (entry, runner)
                    and any(f.startswith("dev/src/" + folder + "/") for folder in folders)
                ]
                if consumers:
                    groups.append({"sources": consumers, "headers": ["<algorithm>", "<cstring>", *headers]})
            if groups:
                cfg["precompile"] = groups
        manifest(
            output / "cx.toml",
            {
                "package": {"name": target, "version": "0.0.0", "cpp": 11},
                "toolchain": {"compiler": "gcc"},
                "native": cfg,
            },
        )
    print(f"{len(members)} programs, {len(all_sources)} distinct source paths")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--precompile", action="store_true")
    args = parser.parse_args()
    overlay(args.root.resolve(), args.precompile)
