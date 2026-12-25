# SPDX-License-Identifier: Apache-2.0
"""Exercise the owned formatter and typed lint entry points."""
import argparse
import json
from pathlib import Path
import subprocess

def run(tool, args, root, source=None):
    result = subprocess.run([str(tool), *args], cwd=root, input=source,
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=30)
    assert result.returncode == 0, result.stderr.decode("utf8","replace") + result.stdout.decode("utf8","replace")
    return json.loads(result.stdout)

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--cxfmt", required=True, type=Path)
    parser.add_argument("--cxlint", required=True, type=Path)
    parser.add_argument("--directory", required=True, type=Path)
    options = parser.parse_args()
    root = options.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    formatted = run(options.cxfmt.resolve(), ["--json","--language","cpp","-"], root, b"int f(){return 42;}\n")
    assert formatted["format"] == "cxfmt/1" and formatted["backend"] == "cxfmt"
    assert "return 42;" in formatted["text"] and formatted["edits"]
    source = root / "narrow.cpp"
    source.write_text("int narrow(double value) { return value; }\n", encoding="utf8")
    report = run(options.compiler.resolve(), ["emit", "editor-facts", "--backend=native","--compile-device=cpu",
                       "-std=c++29",str(source)], root)
    material = root / "narrow-facts.json"
    material.write_text(json.dumps(report), encoding="utf8")
    lint = run(options.cxlint.resolve(), ["--json","--typed-facts",str(material),"--typed-facts-format","cxc",
                    "--checks","cx.narrowing-conversion",str(source)], root)
    assert lint["format"] == "cxlint/1"
    assert any(item["rule"] == "cx.narrowing-conversion" for item in lint["findings"]), lint

if __name__ == "__main__":
    main()
