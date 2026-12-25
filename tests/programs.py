#!/usr/bin/env python3
"""Named programs, workspace examples and entry isolation, entirely offline."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile


def check(ok, details):
    if not ok:
        raise RuntimeError(details)


def exercise(cx, root):
    commands = 0

    def call(*args, status=0, machine=True):
        nonlocal commands
        argv = [str(cx), *map(str, args)]
        if machine:
            argv.insert(2, "--json")
        result = subprocess.run(argv, cwd=root, capture_output=True, text=True, timeout=240)
        commands += 1
        check(result.returncode == status,
              f"{argv} returned {result.returncode}\n{result.stdout[-1400:]}\n"
              f"{result.stderr[-1400:]}")
        return json.loads(result.stdout) if machine else result.stdout.strip()

    def write(path, text):
        file = root / path
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_text(text)
        return file

    workspace = """[workspace]
default = "client"
[workspace.members]
client = "app"
helpers = "helpers"
"""
    package = """[package]
name = "sample"
{default}
[programs]
tool = "src/tools/utility.cpp"
[dev-dependencies]
helpers = "workspace"
"""
    write("cx.toml", workspace)
    manifest = write("app/cx.toml", package.format(default=""))
    write("app/src/main.cpp", '#include <cstdio>\n'
          'int main(int n, char** v){std::puts(n > 1 ? v[1] : "main");}\n')
    write("app/src/lib.cppm", "export module arithmetic;\nexport int two(){return 2;}\n")
    write("app/src/tools/utility.cpp", '#include <cstdio>\nint main(){std::puts("utility");}\n')
    write("app/apps/calc.cpp", '#include <cstdio>\nimport arithmetic;\n'
          'int main(){std::printf("%d\\n", two()*21);}\n')
    broken = write("app/apps/broken.cpp", '#error "must be skipped"\n')
    write("app/examples/add.cpp", '#include <cstdio>\nimport arithmetic;\nimport extra;\n'
          'int main(){std::printf("%d\\n", two()+forty());}\n')
    write("app/tests/probe.cpp", "import arithmetic;\nint main(){return two()!=2;}\n")
    write("helpers/cx.toml", '[package]\nname="helpers"\nexports=["extra"]\n')
    write("helpers/src/lib.cppm", "export module extra;\nexport int forty(){return 40;}\n")
    listing = call("run", "--list")
    check(listing["format"] == "cx-programs/1" and listing["package"] == "client", listing)
    check([p["name"] for p in listing["entries"]] == ["broken", "calc", "main", "tool", "add"]
          and not any(p["default"] for p in listing["entries"]), listing)
    check(not (root / ".cx").exists() and not (root / "cx.lock").exists(),
          "listing compiled or changed the project")
    ambiguous = call("run", "--offline", "-j", "1", status=1)
    check(ambiguous["error"]["code"] == "entry" and ambiguous["selection"]["choices"] ==
          ["broken", "calc", "main", "tool"], ambiguous)
    manifest.write_text(package.format(default='default-run = "calc"'))
    listing = call("run", "--list", "-p", "client")
    check([p["name"] for p in listing["entries"] if p["default"]] == ["calc"], listing)
    call("lock", "--dev", "--offline")
    lock = (root / "cx.lock").read_bytes()
    common = ["--locked", "--offline", "-j", "1"]
    plain = call("run", *common)
    check(plain["stdout"].strip() == "42" and plain["program"]["name"] == "calc", plain)
    main = call("run", *common, "--bin", "main", "--", "--json")
    check(main["stdout"].strip() == "--json" and main["program"]["path"] == "src/main.cpp",
          main)
    tool = call("run", *common, "--bin", "tool")
    check(tool["stdout"].strip() == "utility", tool)
    example = call("run", *common, "--example", "add")
    check(example["program"]["kind"] == "example" and example["stdout"].strip() == "42", example)
    paths = [Path(item["executable"]) for item in [plain, main, tool, example]]
    check(len(set(paths)) == 4 and all(p.is_file() for p in paths), paths)
    checked = call("check", *common, "--example", "add")
    check(checked["programs"]["client"]["path"] == "examples/add.cpp" and
          not checked["outputs"], checked)
    built = call("build", *common, "--bin", "tool")
    check(built["outputs"]["client"] == tool["executable"] and built["compiled"] == 0 and
          all("broken.cpp" not in x["label"] for x in built["units"]), built)
    call("test", *common)
    check(call("dev", "watch", "run", *common, "--bin", "tool", "--once", machine=False) == "utility",
          "the watch path launched the wrong binary")
    unknown = call("run", *common, "--example", "absent", status=1)
    check(unknown["selection"] == {"option": "--example", "choices": ["add"]}, unknown)
    call("run", *common, "--bin", "broken", status=1)
    broken.write_text('int main(){return 0;}\n')
    call("run", *common, "--bin", "broken")
    broken.write_text('#error "no stale launch"\n')
    failure = call("run", *common, "--bin", "broken", status=1)
    check(failure["error"]["code"] == "compiler", failure)
    check((root / "cx.lock").read_bytes() == lock, "a locked selection changed cx.lock")
    manifest.write_text(package.format(default='default-run = "absent"'))
    check(call("run", "--list", status=1)["error"]["code"] == "entry", "unknown default")
    check(call("project", "config", "--check", status=1)["diagnostics"][0]["code"] == "entry", "unchecked default")
    manifest.write_text(package.format(default="").replace("src/tools/utility.cpp", "../out.cpp"))
    check(call("run", "--list", status=1)["error"]["code"] == "path", "escaped entry")
    manifest.write_text(package.format(default="").replace("src/tools/utility.cpp", "src/main.cpp"))
    check(call("run", "--list", status=1)["error"]["code"] == "entry", "reused entry")
    print(f"Passed {commands} named program commands on {os.name}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--tmp", type=Path, required=True)
    options = parser.parse_args()
    options.tmp.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=options.tmp, prefix="program choices ") as folder:
        exercise(options.cx.resolve(strict=True), Path(folder))
