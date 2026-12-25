#!/usr/bin/env python3
"""Actual public formatter TOML width-off and mixed-line byte range behavior."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

class FormatterPublic(unittest.TestCase):
    def invoke(self, root, *args, code=0):
        p=subprocess.run([CX,"fmt",*args,"--json"],cwd=root,capture_output=True,text=True,timeout=30)
        self.assertEqual(p.returncode,code,p.stdout+p.stderr)
        return json.loads(p.stdout)
    def test_toml_unlimited_width(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            (root/"cx.toml").write_text('[package]\nname="fmt-width"\nversion="0.1.0"\ncpp=29\n')
            style=root/"style.toml"
            style.write_text("[style]\ncolumn-limit = 0\n")
            cpp=root/"main.cpp"
            cpp.write_text("f(abcdefghijklmno,second_argument,third_argument);")
            self.invoke(root,"main.cpp","--config","style.toml","--write")
            self.assertEqual(cpp.read_text(),"f(abcdefghijklmno, second_argument, third_argument);\n")
            self.invoke(root,"main.cpp","--config","style.toml","--check")
            style.write_text("[style]\ncolumn-limit = 20\n")
            self.invoke(root,"main.cpp","--config","style.toml","--write")
            self.assertIn(",\n    second_argument",cpp.read_text())
    def test_mixed_endings_range_write(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            (root/"cx.toml").write_text('[package]\nname="fmt-range"\nversion="0.1.0"\ncpp=29\n')
            cpp=root/"main.cpp"
            source=b"int a=1;\rint b=2;\r\nint c=3;\n"
            cpp.write_bytes(source)
            start=source.index(b"int b");end=source.index(b"int c")
            self.invoke(root,"main.cpp","--start-byte",str(start+2),"--end-byte",str(start+4),"--write")
            actual=cpp.read_bytes()
            self.assertTrue(actual.startswith(source[:start]))
            self.assertTrue(actual.endswith(source[end:]))
            self.assertIn(b"int b = 2;",actual)

if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("--cx",required=True,type=Path)
    args,remaining=p.parse_known_args()
    CX=str(args.cx.resolve())
    unittest.main(argv=[__file__,*remaining])
