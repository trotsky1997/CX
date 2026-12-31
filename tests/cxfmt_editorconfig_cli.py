#!/usr/bin/env python3
# Source fixture for the standalone and workspace formatting policy.
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxfmt", required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="cx-fmt-config-") as tmp:
        root = Path(tmp)
        (root / ".editorconfig").write_text("root = true\n[*.cpp]\nindent_style = space\nindent_size = 2\n", encoding="utf-8")
        file = root / "main.cpp"
        file.write_text("int f(){\nreturn 1;\n}\n", encoding="utf-8")
        result = subprocess.run([args.cxfmt, str(file), "--json"], cwd=root, capture_output=True, text=True)
        assert result.returncode == 0, result.stderr
        row = json.loads(result.stdout)
        assert "  return" in row["text"]
        config = root / "fmt.toml"
        config.write_text('[style]\nindent-width = 4\ninclude-order = "sort"\n', encoding="utf-8")
        file.write_text('#include "z.h"\n#include "a.h"\nint f(){return 1;}\n', encoding="utf-8")
        result = subprocess.run([args.cxfmt, str(file), "--config", str(config), "--json"], cwd=root, capture_output=True, text=True)
        assert result.returncode == 0, result.stderr
        text = json.loads(result.stdout)["text"]
        assert text.index('"a.h"') < text.index('"z.h"')

        manifest = root / "input.toml"
        for source, settings, code in [
            ("x=1\n", "[style]\ncolumn-limit=0\ncolumnLimit=80\n", "CXFMT202"),
            ("x=1\n", "[style\n", "CXFMT201"),
            ("x=1\nx=2\n", "[style]\nindentWidth=2\n", "CXFMT201"),
            ("x=1\r\ny={a=1,}\r\n", "style={indentWidth=2}", "CXFMT201"),
            ("x={a={b=1}, a.c=2}", "", "CXFMT201"),
            ("x=1e309", "", "CXFMT201"),
            ("x=" + "[" * 257 + "0" + "]" * 257, "", "CXFMT201"),
        ]:
            manifest.write_bytes(source.encode())
            config.write_bytes(settings.encode())
            result = subprocess.run(
                [args.cxfmt, str(manifest), "--config", str(config), "--write", "--json"],
                cwd=root, capture_output=True, text=True)
            assert result.returncode == 2, result
            report = json.loads(result.stdout)
            assert not report["ok"] and report["diagnostics"][0]["code"] == code
            assert not report.get("written") and not report.get("edits")
            assert manifest.read_bytes() == source.encode()

if __name__ == "__main__":
    main()
