#!/usr/bin/env python3
"""A failed native test build must never execute its previously built binary."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import unittest


class TestBuildFailure(unittest.TestCase):
    def test_compile_and_link_failure_do_not_execute_old_test(self):
        with tempfile.TemporaryDirectory(prefix="cx-native-test-build-failure-") as tmp:
            root=Path(tmp)
            (root/"cx.toml").write_text("""[package]
name="build-failure"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources=["main.cpp"]
""")
            manifest=root/"cx.toml"
            original=manifest.read_text()
            source=root/"main.cpp"
            marker=root/"observations.txt"
            def program(text,extra="",expression="0"):
                return ('#include <fstream>\n'+extra+'\nint main(){std::ofstream out("observations.txt",'
                        f'std::ios::app);out<<"{text}\\n";return {expression};}}\n')
            source.write_text(program("initial"))
            def call(*args,status=0):
                proc=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,
                                    capture_output=True,text=True,timeout=120)
                self.assertEqual(proc.returncode,status,proc.stdout+proc.stderr)
                return json.loads(proc.stdout)
            call("lock","--dev")
            lock=(root/"cx.lock").read_bytes()
            passed=call("test","--locked","-j2")
            self.assertEqual((passed["passed"],passed["failed"],passed["skipped"]),(1,0,0))
            self.assertEqual(marker.read_text(),"initial\n")
            source.write_text('#error intentional compile failure\n'+program("must-not-run"))
            compile_failure=call("test","--locked","--affected","-j2",status=1)
            self.assertEqual(compile_failure["error"]["code"],"compiler")
            self.assertNotIn("cases",compile_failure)
            self.assertEqual(marker.read_text(),"initial\n")
            self.assertEqual((root/"cx.lock").read_bytes(),lock)
            source.write_text(program("must-not-run"))
            manifest.write_text(original+'\nlink=["-lcx_owned_test_missing_link_library"]\n')
            call("lock","--dev")
            link_lock=(root/"cx.lock").read_bytes()
            link_failure=call("test","--locked","--affected","-j2",status=1)
            self.assertEqual(link_failure["error"]["code"],"compiler")
            self.assertIn("linking",link_failure["error"]["message"].lower())
            self.assertIn("cx_owned_test_missing_link_library",link_failure["error"]["message"])
            self.assertNotIn("cases",link_failure)
            self.assertEqual(marker.read_text(),"initial\n")
            self.assertEqual((root/"cx.lock").read_bytes(),link_lock)
            manifest.write_text(original)
            call("lock","--dev")
            repaired_lock=(root/"cx.lock").read_bytes()
            source.write_text(program("repaired"))
            repaired=call("test","--locked","--affected","-j2")
            self.assertEqual((repaired["passed"],repaired["failed"],repaired["skipped"]),(1,0,0))
            self.assertEqual(marker.read_text(),"initial\nrepaired\n")
            self.assertEqual((root/"cx.lock").read_bytes(),repaired_lock)
            print("real native test ran initial only; compile and link failure did not execute old binary or report cases; repaired test ran exactly once",flush=True)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx",type=Path,required=True)
    args=parser.parse_args()
    CX=str(args.cx.resolve(strict=True))
    unittest.main(argv=[__file__])
