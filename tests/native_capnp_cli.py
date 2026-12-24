"""Normal builtin generation and MSVC preparation source cases; not run while authoring."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", type=Path, required=True)
    selected = parser.parse_args()
    executable = selected.cx.resolve()

    class NativeCapnp(unittest.TestCase):
        def test_real_builtin_generation_and_normal_msvc_preparation(self):
            with tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary)
                (root / "person.capnp").write_text('@0xbad0bad0bad0bad1; struct Person { id @0 :UInt64; }\n', encoding="utf-8")
                capnp = {"input": "person.capnp", "stem": "generated/person", "namespace": "example", "module": "example.person"}
                specification = {"actions": [{"id": "schema", "builtin": "capnp", "capnp": capnp,
                    "outputs": ["generated/person.hpp", "generated/person.cppm"]}]}
                source = root / "generation.json"
                source.write_text(json.dumps(specification), encoding="utf-8")
                def call(*arguments):
                    return subprocess.run([str(executable), *map(str, arguments)], cwd=root, capture_output=True, text=True, timeout=30)
                planned = call("generate", "plan", "--root", root, "--from", source)
                self.assertEqual(planned.returncode, 0, planned.stdout + planned.stderr)
                plan = json.loads(planned.stdout)
                self.assertEqual(plan["actions"][0]["builtin"], "capnp")
                self.assertFalse((root / "generated").exists())
                blocked = call("generate", "run", "--root", root, "--from", source)
                self.assertNotEqual(blocked.returncode, 0)
                self.assertFalse((root / "generated").exists())
                generated = call("generate", "run", "--root", root, "--from", source, "--allow-tools")
                self.assertEqual(generated.returncode, 0, generated.stdout + generated.stderr)
                self.assertTrue(json.loads(generated.stdout)["results"][0]["generation"]["materialized"])
                self.assertIn("struct Person", (root / "generated/person.hpp").read_text(encoding="utf-8"))
                self.assertIn("export module example.person;", (root / "generated/person.cppm").read_text(encoding="utf-8"))
                request = {"descriptor": {"format": "cx-msvc-toolchain/1", "family": "msvc", "host": "x64", "target": "x64",
                    "tools": {"cl": "cl.exe", "link": "link.exe", "lib": "lib.exe"}, "environment": {}},
                    "generators": specification, "units": [{"source": "main.cpp", "object": "out/main.obj", "standard": 20}],
                    "target": {"kind": "app", "output": "out/owned.exe", "objects": ["out/main.obj"]}}
                project = root / "request.json"
                project.write_text(json.dumps(request), encoding="utf-8")
                normal = call("msvc", "plan", "--root", root, "--from", project)
                self.assertEqual(normal.returncode, 0, normal.stdout + normal.stderr)
                ordinary = json.loads(normal.stdout)
                self.assertEqual(ordinary["generators"]["actions"][0]["builtin"], "capnp")
                self.assertEqual(ordinary["phases"][0]["kind"], "generators")
                self.assertEqual(ordinary["actions"][0]["kind"], "compile")

    return 0 if unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(NativeCapnp)).wasSuccessful() else 1

if __name__ == "__main__":
    raise SystemExit(main())
