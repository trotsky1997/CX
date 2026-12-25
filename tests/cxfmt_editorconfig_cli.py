#!/usr/bin/env python3
# Source fixture for the standalone and workspace formatting policy.
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import runpy
trace = runpy.run_path(str(Path(__file__).with_name("cxfmt_editor_trace.py")))["trace"]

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

        dir1 = root / "child"; dir1.mkdir()
        dir2 = dir1 / "grand"; dir2.mkdir()
        (dir1 / ".editorconfig").write_text("[*.cpp]\nindent_size = UnSet\n")
        (dir2 / ".editorconfig").write_text("[*.cpp]\nindent_size = 6\n")
        for directory, width in ((root, 2), (dir1, 4), (dir2, 6)):
            file = directory / "config.cpp"
            before = "// 設定\nint f() {\nreturn 1;\n}\n".encode()
            file.write_bytes(before)
            pos = before.index(b"return")
            trace(args.cxfmt, root, file, before[:pos] + b" " * width + before[pos:],
                  edits=[(pos, pos, b" " * width)])
        file = root / "headers.cpp"
        src = b'// headers\n%:include "z.h"\n#include <a>\n'
        file.write_bytes(src); start = src.index(b'%:')
        trace(args.cxfmt, root, file, src, edits=[])
        trace(args.cxfmt, root, file, src, "--config", config, "--start-byte", start,
              "--end-byte", src.index(b'\n', start), edits=[])
        expected = b'#include <a>\n%:include "z.h"\n'
        trace(args.cxfmt, root, file, src[:start] + expected, "--config", config,
              "--start-byte", start, "--end-byte", len(src), edits=[(start, len(src)-1, expected[:-1])])

if __name__ == "__main__":
    main()
