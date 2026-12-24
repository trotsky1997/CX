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

if __name__ == "__main__":
    main()
