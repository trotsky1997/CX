#!/usr/bin/env python3
"""Real native generator chain, permission, incremental consumers and fail-stop."""
import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


class GeneratedSourceChain(unittest.TestCase):
    def test_native_generator_chain(self):
        with tempfile.TemporaryDirectory(prefix="cx-native-generator-chain-") as tmp:
            root=Path(tmp)
            (root/"cx.toml").write_text("""[package]
name="generated-chain"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="app"
modules=false
sources=["main.cpp","generated/value.cpp"]
[native.generators]
[[native.generators.actions]]
id="consume"
program="__PYTHON__"
arguments=["generator.py","consume"]
directory="."
inputs=["generator.py","generated/seed.txt"]
outputs=["generated/value.cpp","generated/consume.log"]
depends-on=[]
[[native.generators.actions]]
id="produce"
program="__PYTHON__"
arguments=["generator.py","produce"]
directory="."
inputs=["generator.py","input.txt"]
outputs=["generated/seed.txt","generated/produce.log"]
depends-on=[]
""".replace('"__PYTHON__"',json.dumps(sys.executable)))
            (root/"main.cpp").write_text('#include <cstdio>\nint generated_value();\nint main(){std::printf("%d\\n",generated_value());}\n')
            (root/"input.txt").write_text("17\n")
            (root/"generator.py").write_text(r"""
from pathlib import Path
import sys
step=sys.argv[1]
Path("generated").mkdir(exist_ok=True)
with Path("generated").joinpath(step+".log").open("a") as stream:
    stream.write(step+"\n")
def publish(path, value):
    path.parent.mkdir(exist_ok=True)
    if not path.exists() or path.read_text()!=value:
        path.write_text(value)
if step=="produce":
    value=Path("input.txt").read_text().strip()
    if value=="undeclared":
        Path("generated/unlisted.hpp").write_text("// should not be accepted\n")
        value="31"
    if not value.isdigit():
        sys.exit(11)
    publish(Path("generated/seed.txt"),value+"\n")
elif step=="consume":
    value=int(Path("generated/seed.txt").read_text())
    publish(Path("generated/value.cpp"),f"int generated_value(){{return {value};}}\n")
else:
    sys.exit(12)
""")
            def call(*args,status=0):
                proc=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,
                                    capture_output=True,text=True,timeout=120)
                self.assertEqual(proc.returncode,status,proc.stdout+proc.stderr)
                return json.loads(proc.stdout)
            denied=call("build",status=1)
            self.assertIn("allow-tools",denied["error"]["message"])
            self.assertFalse((root/"generated").exists())
            self.assertFalse((root/"generated/value.cpp").exists())
            def events():
                return [(root/f"generated/{step}.log").read_text().splitlines() for step in ("produce","consume")]
            first=call("build","--allow-tools","-j2")
            self.assertEqual(first["compiled"],2,first)
            self.assertEqual(events(),[["produce"],["consume"]])
            exe=Path(first["outputs"]["generated-chain"])
            if not exe.is_absolute():
                exe=root/exe
            def run(expected):
                proc=subprocess.run([str(exe)],cwd=root,text=True,capture_output=True,timeout=20,check=True)
                self.assertEqual(proc.stdout.strip(),str(expected))
            run(17)
            lock=(root/"cx.lock").read_bytes()
            warm=call("build","--allow-tools","--locked","-j2")
            self.assertEqual(warm["compiled"],0,warm)
            self.assertEqual(events(),[["produce"]*2,["consume"]*2])
            run(17)
            (root/"input.txt").write_text("23\n")
            edited=call("build","--allow-tools","--locked","-j2")
            self.assertEqual(edited["compiled"],1,edited)
            run(23)
            self.assertEqual(events(),[["produce"]*3,["consume"]*3])
            (root/"input.txt").write_text("undeclared\n")
            stale=call("build","--allow-tools","--locked","-j2",status=1)
            self.assertEqual(stale["error"]["code"],"stale")
            run(23)
            (root/"generated/unlisted.hpp").unlink()
            # Restore a successful declared generation before testing failure.
            (root/"input.txt").write_text("23\n")
            call("build","--allow-tools","--locked","-j2")
            (root/"input.txt").write_text("invalid\n")
            failed=call("build","--allow-tools","--locked","-j2",status=1)
            self.assertEqual(failed["error"]["code"],"generator")
            self.assertEqual(events(),[["produce"]*6,["consume"]*5])
            self.assertEqual((root/"generated/value.cpp").read_text(),"int generated_value(){return 23;}\n")
            run(23)
            self.assertEqual((root/"cx.lock").read_bytes(),lock)
            print("tool denied without permission; inferred produce->consume; actual values 17,17,23; compiled 2,0,1; failed producer stopped dependent and retained executable",flush=True)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx",type=Path,required=True)
    args=parser.parse_args()
    CX=str(args.cx.resolve(strict=True))
    unittest.main(argv=[__file__])
