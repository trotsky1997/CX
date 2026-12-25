# SPDX-License-Identifier: Apache-2.0
import argparse
from pathlib import Path
import runpy
import tempfile

trace = runpy.run_path(str(Path(__file__).with_name("cxfmt_editor_trace.py")))["trace"]
p = argparse.ArgumentParser()
p.add_argument("--cxfmt", required=True)
exe = p.parse_args().cxfmt
with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp); file = root / "asset.cpp"
    before = ('\ufeff%:/* 條件 */if A\r\n#/**/embed "never-read.bin" prefix( 7, ) \\\r\n'
              '   suffix(, 1) /* untouched */\r\n%:/**/endif\r\n').encode()
    start = before.index(b"#")
    file.write_bytes(before)
    trace(exe, root, file, before[:start] + b"    " + before[start:],
          "--start-byte", start, "--end-byte", start+4, edits=[(start, start, b"    ")])
