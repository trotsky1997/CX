#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Install actual public headers, relocate the prefix and use it offline."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

CX = None


class HeaderInstallation(unittest.TestCase):
    def setUp(self):
        arena = tempfile.TemporaryDirectory(prefix="cx-cps-header-install-")
        self.addCleanup(arena.cleanup)
        self.root = Path(arena.name).resolve()
        self.source = self.root / "source"
        self.prefix = self.root / "prefix"
        self.moved = self.root / "moved"
        self.source.mkdir()
        for name, content in {
            "geometry.hpp": '#pragma once\n#include <geometry_base.hpp>\ninline int area(){return base()+2;}\n',
            "geometry_base.hpp": "#pragma once\ninline int base(){return 40;}\n",
            "private.hpp": "#pragma once\n",
        }.items():
            (self.source / name).write_text(content, encoding="utf-8")
        self.layout = self.root / "layout.json"
        self.data = {
            "format": "cx-cps-native-package-layout/1",
            "packages": [self.package("Geometry", "geometry.hpp", "GeometryBase"),
                         self.package("GeometryBase", "geometry_base.hpp")],
        }

    def package(self, name, header, dependency=None):
        component = {"type": "interface"}
        description = {"cps_version": "0.15", "name": name, "version": "1.0",
                       "default_components": ["Headers"], "components": {"Headers": component}}
        if dependency:
            description["requires"] = {dependency: {"version": "1.0"}}
            component["compile_requires"] = [dependency + ":Headers"]
        return {
            "package": name, "version": "1.0", "sourceRoot": str(self.source),
            "descriptor": f"lib/cps/{name}/{name}.cps", "description": description,
            "publicHeaders": [{"component": "Headers", "sourceRoot": str(self.source),
                               "installInclude": f"include/{name}", "headers": [header]}],
        }

    def invoke(self, *args, cwd=None):
        return subprocess.run([str(CX), *map(str, args)], cwd=cwd or self.root,
                              capture_output=True, text=True, timeout=120,
                              env={**os.environ, "NO_COLOR": "1"})

    def report(self, *args, cwd=None):
        result = self.invoke(*args, cwd=cwd)
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
        return json.loads(result.stdout)

    def install(self):
        self.layout.write_text(json.dumps(self.data), encoding="utf-8")
        report = self.report("cps", "install-package", "--installation", self.layout,
                             "--destination", self.prefix, "--json")
        self.assertTrue(report["ok"])
        self.assertTrue(report["materialized"])
        self.assertTrue((self.prefix / "include/Geometry/geometry.hpp").is_file())
        self.assertTrue((self.prefix / "include/GeometryBase/geometry_base.hpp").is_file())
        self.assertFalse(any(self.prefix.rglob("private.hpp")))

    def descriptors(self):
        return (self.moved / "lib/cps/Geometry/Geometry.cps",
                self.moved / "lib/cps/GeometryBase/GeometryBase.cps")

    def test_install_relocate_consume_public_interface(self):
        self.install()
        self.prefix.rename(self.moved)
        geometry, base = self.descriptors()
        owned = self.report("cps", "installed-component", "--destination", self.moved,
                            "--from", "lib/cps/Geometry/Geometry.install.json",
                            "--name", "Geometry", "--component", "Headers", "--json")
        self.assertEqual(owned["package"], "Geometry")
        self.assertIn("include/Geometry/geometry.hpp",
                      [entry["destination"] for entry in owned["files"]])
        offline = self.report("cps", "offline-usage", "--from", geometry,
                              "--name", "Geometry", "--component", "Headers",
                              "--package-file", base, "--json")
        self.assertEqual(offline["format"], "cx-cps-offline-usage/1")
        self.assertFalse(offline["fetched"])
        self.assertFalse(offline["dependencySearchPerformed"])
        self.assertEqual({row["package"] for row in offline["selected"]},
                         {"Geometry", "GeometryBase"})
        paths = set(offline["usage"]["includes"])
        self.assertIn(str(self.moved / "include/Geometry"), paths)
        self.assertIn(str(self.moved / "include/GeometryBase"), paths)
        self.assertFalse(any(str(self.prefix) in path for path in paths))
        project = self.root / "consumer"
        project.mkdir()
        (project / "cx.toml").write_text(
            '[package]\nname="cps-header-install-demo"\ncpp=23\n'
            '[dependencies]\ngeometry={cps="Geometry",descriptor="../moved/lib/cps/Geometry/Geometry.cps",'
            'version="1.0",exact=true,components=["Headers"]}\n'
            '[native]\nkind="app"\nsources=["main.cpp"]\n', encoding="utf-8")
        (project / "main.cpp").write_text(
            '#include <geometry.hpp>\nint main(){return area()==42?0:1;}\n', encoding="utf-8")
        self.report("build", "--offline", "--compiler", "cxc", "--json", cwd=project)
        run = self.report("run", "--offline", "--compiler", "cxc", "--json", cwd=project)
        self.assertEqual(run["format"], "cx-process/1")
        self.assertEqual(run["exitCode"], 0)

    def test_offline_usage_refuses_unlisted_dependency(self):
        self.install()
        self.prefix.rename(self.moved)
        geometry, base = self.descriptors()
        self.assertTrue(base.is_file())
        result = self.invoke("interop", "cps", "offline-usage", "--from", geometry, "--name",
                             "Geometry", "--component", "Headers", "--json")
        self.assertNotEqual(result.returncode, 0, result.stderr + result.stdout)
        self.assertIn("GeometryBase", result.stdout + result.stderr)

    def test_missing_source_header_refuses_materialization(self):
        self.data["packages"][0]["publicHeaders"][0]["headers"].append("absent.hpp")
        self.layout.write_text(json.dumps(self.data), encoding="utf-8")
        result = self.invoke("interop", "cps", "install-package", "--installation", self.layout,
                             "--destination", self.prefix, "--json")
        self.assertNotEqual(result.returncode, 0, result.stderr + result.stdout)
        report = json.loads(result.stdout)
        self.assertEqual(report["error"]["code"], "cps-native-runtime")
        self.assertIn("Explicit public files", report["error"]["message"])
        self.assertIn("No such file or directory", report["error"]["message"])
        self.assertIn("absent.hpp", report["error"]["message"])
        self.assertNotIn(str(self.source), report["error"]["message"])
        self.assertFalse(self.prefix.exists())


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    opts, extra = parser.parse_known_args()
    CX = opts.cx.resolve()
    unittest.main(argv=[__file__, *extra])
