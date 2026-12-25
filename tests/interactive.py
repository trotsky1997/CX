#!/usr/bin/env python3
"""C++ expression, REPL, temporary package and module session coverage."""
import argparse
import hashlib
import io
import json
import os
from pathlib import Path
import subprocess
import tempfile
import zipfile


def check(value, why):
    if not value:
        raise RuntimeError(why)


def run(cx, root):
    count = 0

    def call(*args, source=None, status=0, machine=True):
        nonlocal count
        cmd = [str(cx), *map(str, args), *(["--json"] if machine else [])]
        env = dict(os.environ, NO_COLOR="1", HTTPS_PROXY="http://127.0.0.1:1",
                   https_proxy="http://127.0.0.1:1", ALL_PROXY="http://127.0.0.1:1",
                   NO_PROXY="", no_proxy="")
        result = subprocess.run(cmd, input=source, capture_output=True, text=True, cwd=root,
                                timeout=300, env=env)
        check(result.returncode == status,
              f"{cmd} returned {result.returncode}\n{result.stderr[-1200:]}\n"
              f"{result.stdout[-3000:]}")
        count += 1
        return json.loads(result.stdout) if machine else result.stdout.strip()

    sandbox = [] if os.name == "nt" else ["--sandbox"]
    simple = call("tool", "eval", "std::vector<int>{40, 2}", *sandbox, "--timeout", 10)
    check(simple["format"] == "cx-process/1" and simple["rendered"] == "[40, 2]" and
          "vector" in simple["type"] and simple["sandbox"] == bool(sandbox), simple)
    check(call("tool", "eval", "std::vector<int>{42}[0]")["rendered"] == "42", "dangling subscript")
    check(call("tool", "eval", "std::ranges::owning_view(std::vector<int>{42})")["rendered"] == "[42]",
          "display copied a move-only view")
    check(call("tool", "eval", "std::cin.get()", source="*")["rendered"] == "42", "stdin not forwarded")
    check(call("tool", "eval", "--type", 'std::cout << "side effect"')["stdout"].count("side effect")
          == 0, "unevaluated type inquiry ran code")
    check(call("tool", "eval", "1", "--script", "-", status=1)["error"]["code"] == "arguments",
          "ambiguous input accepted")
    check(call("tool", "eval", "--locked", "1", status=1)["error"]["code"] == "arguments",
          "orphan lock accepted")

    header = root / "my header.hpp"
    header.write_text('#include <fstream>\n'
                      'inline int initialize(){std::ofstream("runs", std::ios::app) << "x";'
                      'return 40;}\n')
    program = root / "accepted.cpp"
    commands = """auto x = initialize();
std::vector<int> values{x};
++x;
values.push_back(++x);
:type ++x
:vars
std::pair{values, std::optional<int>{x}}
:save accepted.cpp
:reset
:vars
:quit
std::abort();
"""
    session = call("tool", "eval", "--with", header, "--script", "-", source=commands)
    steps = session["steps"]
    check(session["format"] == "cx-eval-session/1" and len(steps) == 10 and
          steps[4]["type"] == "int&" and steps[4]["rendered"] == "int&" and
          [b["name"] for b in steps[5]["variables"]] == ["x", "values"] and
          steps[6]["rendered"] == "([40, 42], 42)" and not session["variables"], session)
    check((root / "runs").read_text() == "x", "an initializer was replayed")
    check(hashlib.sha256(program.read_bytes()).hexdigest() == steps[7]["saved"]["sha256"] and
          "cx_interactive_in" not in program.read_text(), "saved program contains session state")
    check(not (root / ".cx").exists() and not (root / "cx.toml").exists(),
          "plain eval created a project")
    check(call("run", program, "-j", "1")["stdout"].strip().endswith("([40, 42], 42)"),
          "saved program did not replay")
    check(call("tool", "eval", "initialize()", "--with", header, "--save", program,
               status=1)["error"]["code"] == "exists" and (root / "runs").read_text() == "xx",
          "existing save path ran the expression or was overwritten")
    check(call("repl", source=":let value = 41\nvalue + 1\n:quit\n", machine=False) == "42",
          "native interactive stdin is not scriptable")

    source = root / "recover.session"
    source.write_text("""int number = 41;
number += ;
number = 50; std::exit(7);
auto ptr = &number;
int x = 1, y = 2;
number + 1
:reset
number
""")
    failed = call("tool", "eval", "--script", source, status=1)
    steps = failed["steps"]
    check(failed["errors"] == 5 and steps[1]["error"]["code"] == "compiler" and
          steps[2]["exitCode"] == 7 and not steps[3]["ok"] and
          steps[4]["error"]["code"] == "session" and steps[5]["rendered"] == "42" and
          steps[-1]["error"]["code"] == "compiler", failed)
    missing = steps[-1]["diagnostics"]
    check(steps[-1]["line"] == 8 and steps[-1]["diagnosticSchema"] == "cx.diagnostics.v1"
          and len([r for r in missing if r.get("code") == "CX4002"
                   and r.get("source") == "<cell>" and r.get("line") == 1]) == 1, failed)

    std = call("tool", "eval", "--import", "std", "-j", "1", "std::tuple{40, 2}")
    check(std["imports"] == ["std"] and std["rendered"] == "(40, 2)", std)
    (root / "src").mkdir()
    manifest = root / "cx.toml"
    manifest.write_text('[package]\nname = "calculator"\nexports = ["pkg_calculator"]\n')
    (root / "src/lib.cppm").write_text('export module pkg_calculator;\n'
                                       'export int answer(int n){return 2*n;}\n')
    (root / "src/main.cpp").write_text('int main(){return 99;}\n')
    call("lock")
    lock = root / "cx.lock"
    before = lock.read_bytes(), manifest.read_bytes()
    args = ["--project", "--locked", "--offline", "-j", "1"]
    first = call("tool", "eval", "answer(21)", *args, *sandbox)
    second = call("tool", "eval", "answer(21)", *args, *sandbox)
    check(first["scope"] == "project" and first["imports"] == ["pkg_calculator"] and
          first["rendered"] == "42" and second["build"]["compiled"] == 0 and
          second["build"]["cached"] >= 2, (first, second))
    project = call("tool", "eval", *args, "--script", "-", source=":let n = answer(20)\nn + 2\n")
    check(project["steps"][1]["rendered"] == "42", project)

    mirror = root / "offline"
    (mirror / "archives").mkdir(parents=True)
    data = io.BytesIO()
    with zipfile.ZipFile(data, "w") as archive:
        archive.writestr("trial/include/trial.hpp", "inline int from_dep(){return 42;}\n")
    sha = hashlib.sha256(data.getvalue()).hexdigest()
    (mirror / "archives" / sha).write_bytes(data.getvalue())
    (mirror / "formula.json").write_text(json.dumps([
        {"name": "trial", "tap": "homebrew/core", "versions": {"stable": "1.2.3"},
         "urls": {"stable": {"url": "https://example.invalid/trial.zip", "checksum": sha}},
         "ruby_source_checksum": {"sha256": "a" * 64}}]))
    dep = ["--dep", "trial=linuxbrew:trial@1.2.3", "--offline",
           "--index-dir", "offline", "--with", "<trial.hpp>", "-j", "1"]
    temp = call("tool", "eval", "from_dep()", *dep)
    check(temp["scope"] == "temporary" and temp["rendered"] == "42", temp)
    check(call("tool", "eval", "--project", "from_dep()", *dep, status=1)["error"]["code"] ==
          "arguments", "temporary dependencies leaked into the project")
    check(before == (lock.read_bytes(), manifest.read_bytes()), "project configuration changed")
    check(call("tool", "eval", "from_dep()", *args, status=1)["error"]["code"] == "compiler",
          "temporary dependency survived the session")
    if first["compiler"]["family"] == "cxc":
        # A fresh CX library defaults to strict mode. Exercise both generated
        # support code and user expressions without weakening the safety mode.
        manifest.write_text(manifest.read_text() + '[safety]\nmode = "strict"\n')
        call("lock")
        strict = call("tool", "eval", *args, "--script", "-", source=(
            ":let n = answer(21)\n:type n\n:let xs = std::array{n, 2}\n"
            ":let both = std::pair{xs, n}\nboth\n"))
        check(strict["steps"][1]["type"] == "int&" and
              strict["steps"][-1]["rendered"] == "([42, 2], 42)", strict)
        rejected = call("tool", "eval", "[](){ int n=42; int *p=&n; return *p; }()", *args, status=1)
        check(rejected["error"]["code"] == "compiler" and
              rejected["diagnosticSchema"] == "cx.diagnostics.v1", rejected)
        pointers = [r for r in rejected["diagnostics"] if r["code"] == "CX1003"]
        check(len(pointers) == 1 and pointers[0]["source"] == "<eval>" and
              pointers[0]["line"] == 1 and "*p" in pointers[0]["excerpt"] and
              pointers[0]["generatedLocations"], rejected)
    print(f"Passed {count} interactive commands on {simple['host']}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--tmp", type=Path, required=True)
    options = parser.parse_args()
    options.tmp.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=options.tmp, prefix="C++ session ") as folder:
        run(options.cx.resolve(strict=True), Path(folder))
