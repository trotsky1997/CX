#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Real pinned-Git collector fixtures, without running upstream recipes."""
import argparse
from copy import deepcopy
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import vcpkg_catalog as collector
import upstream_catalog as catalog

GIT = "git"


def digest_tree(root):
    return {p.relative_to(root).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in root.rglob("*") if p.is_file()}


class Fixture:
    def __init__(self, root):
        self.root = root;root.mkdir()
        self.env = {k:v for k,v in os.environ.items() if not k.startswith("GIT_")}
        self.env.update(GIT_AUTHOR_NAME="CX fixture", GIT_AUTHOR_EMAIL="fixture@example.invalid",
                        GIT_COMMITTER_NAME="CX fixture", GIT_COMMITTER_EMAIL="fixture@example.invalid",
                        GIT_AUTHOR_DATE="2026-12-01T00:00:00+00:00", GIT_COMMITTER_DATE="2026-12-01T00:00:00+00:00")
        self.git("init", "-q");self.git("config", "core.autocrlf", "false")
        self.alpha = {"name":"alpha", "version-semver":"1.2.3", "port-version":1,
            "description":["Alpha", "library"], "license":None, "homepage":"https://example.invalid/alpha",
            "supports":"!uwp & (windows | linux)",
            "default-features":["ssl", {"name":"gui", "platform":"windows"}],
            "features":{"ssl":{"description":"TLS", "dependencies":[{"name":"tool", "host":True}]},
                        "gui":{"description":"GUI", "supports":"windows"}},
            "dependencies":["zlib", {"name":"bravo", "platform":"windows", "host":False,
                "version>=":"1.0#2", "default-features":False, "features":[{"name":"x", "platform":"x64"}],
                "$upstream-extension":{"unchanged":True}}],
            "$unknown":{"preserve":[1,True,None]}}
        self.write("ports/alpha/vcpkg.json", self.alpha)
        self.write("ports/alpha/portfile.cmake", "message(FATAL_ERROR \"MUST NEVER EXECUTE\")\n")
        self.write("ports/bravo/CONTROL", "Source: bravo\nVersion: 1.0\nPort-Version: 2\nDescription: old format\n continued text\nBuild-Depends: alpha[core,ssl] (!windows | linux), zlib\nDefault-Features: extra\nX-Custom: retained\n\nFeature: extra\nDescription: Optional capability\nBuild-Depends: zlib\n")
        self.commit()
        alpha_tree=self.git("rev-parse", "HEAD:ports/alpha")
        bravo_tree=self.git("rev-parse", "HEAD:ports/bravo")
        self.write("versions/baseline.json", {"default":{"alpha":{"baseline":"1.2.3","port-version":1},
                                                           "bravo":{"baseline":"1.0","port-version":2}}})
        self.write("versions/a-/alpha.json", {"versions":[{"version-semver":"1.2.3","port-version":1,"git-tree":alpha_tree},
                                                         {"version-string":"old","git-tree":"1"*40}],"$unknown":"retained"})
        self.write("versions/b-/bravo.json", {"versions":[{"version-string":"1.0","port-version":2,"git-tree":bravo_tree}]})
        self.write("versions/r-/removed.json", {"versions":[{"version-date":"2020-01-01","git-tree":"2"*40}]})
        self.revision=self.commit()

    def git(self,*args,input=None):
        return subprocess.check_output([GIT,"-C",str(self.root),*args],env=self.env,input=input,
                                       stderr=subprocess.PIPE,text=True).strip()
    def write(self,path,value):
        path=self.root/path;path.parent.mkdir(parents=True,exist_ok=True)
        path.write_bytes((json.dumps(value,sort_keys=True,indent=2)+"\n").encode() if not isinstance(value,str) else value.encode())
    def commit(self):
        self.git("add","--all");self.git("commit","-q","-m","fixture")
        return self.git("rev-parse","HEAD")


class CollectorTests(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory(prefix="cx-vcpkg-collector-")
        self.root=Path(self.temp.name);self.f=Fixture(self.root/"repo")
    def tearDown(self):
        self.temp.cleanup()
    def collect(self,out="collected",revision=None,**kw):
        return collector.collect(self.f.root,revision or self.f.revision,self.root/out,
            git=GIT,url="https://example.invalid/vcpkg",**kw)
    def report(self,out="collected"):
        return json.loads((self.root/out/"collection.json").read_bytes())
    def records(self,out="collected"):
        return [json.loads(x) for x in (self.root/out/"records.jsonl").read_bytes().splitlines()]

    def test_normalized_current_control_and_history(self):
        result=self.collect(require_complete_current=True)
        self.assertTrue(result["coverage"]["currentCatalog"])
        self.assertFalse(result["coverage"]["historicalVersions"])
        self.assertEqual(result["coverage"]["status"],"partial")
        counts=result["counts"]
        self.assertEqual((counts["portDirectories"],counts["records"],counts["versionDocuments"],counts["versionReferences"]),(2,2,3,4))
        self.assertEqual(counts["historicalOnlyPorts"],1)
        alpha,bravo=self.records()
        self.assertEqual(alpha["version"],"1.2.3#1")
        self.assertEqual(alpha["revision"]["port-version"],1)
        self.assertEqual(alpha["vcpkg"]["manifest"],self.f.alpha)
        self.assertEqual(alpha["description"],"Alpha library")
        self.assertEqual(alpha["dependencies"][1]["condition"],"windows")
        self.assertNotIn("active",alpha["dependencies"][1])
        self.assertEqual(alpha["dependencies"][1]["$upstream-extension"],{"unchanged":True})
        self.assertEqual(alpha["features"],self.f.alpha["features"])
        self.assertIsNone(alpha["source"])
        self.assertEqual(bravo["version"],"1.0#2")
        self.assertEqual(bravo["dependencies"][0]["features"],["ssl"])
        self.assertFalse(bravo["dependencies"][0]["default-features"])
        self.assertEqual(bravo["dependencies"][0]["condition"],"!windows | linux")
        self.assertEqual(bravo["vcpkg"]["control"]["paragraphs"][0]["X-Custom"],"retained")
        self.assertEqual(alpha["provenance"]["commit"],self.f.revision)

    def test_control_folding_and_ambiguous_history_references(self):
        doc,raw=collector.parse_control(b"Source: old\nVersion: 1\nDefault-Features:\nBuild-Depends: alpha[core,ssl]\n (windows | linux), zlib\nSupports: !uwp\n & !xbox\n")
        self.assertEqual(doc["default-features"],[])
        self.assertEqual(doc["supports"],"!uwp & !xbox")
        self.assertEqual(doc["dependencies"][0]["platform"],"windows | linux")
        refs,warnings=collector.history_document({"versions":[{"version-string":"","git-tree":"1"*40},
            {"version":"1","git-tree":"2"*40},{"version-string":"1","git-tree":"3"*40}]},"old","fixture")
        self.assertEqual(len(refs),3)
        self.assertEqual(refs[0]["version"],"")
        self.assertTrue(any("duplicate" in x for x in warnings))

    def test_real_producer_build_validate_query(self):
        self.collect()
        built=catalog.build_snapshot(self.root/"collected/ingest.json",self.root/"catalog")
        validated=catalog.validate_snapshot(self.root/"catalog")
        self.assertEqual(built["snapshotId"],validated["snapshotId"])
        query=catalog.query_snapshot(self.root/"catalog",name="alpha",capability="metadata-only")
        self.assertEqual(query["matches"],1)
        self.assertEqual(query["records"][0]["package"]["vcpkg"]["manifest"],self.f.alpha)
        self.assertEqual(query["records"][0]["capability"]["recipeExecution"],"not-run")
        self.assertEqual(query["records"][0]["package"]["releases"][1]["tree"],"1"*40)

    def test_actual_isolated_cli_json(self):
        command=[sys.executable,"-I",str(ROOT/"tools/vcpkg_catalog.py"),"--repo",str(self.f.root),
                 "--revision",self.f.revision,"--out",str(self.root/"cli"),
                 "--url","https://example.invalid/vcpkg","--git",GIT,"--require-complete-current"]
        child=subprocess.run(command,capture_output=True,text=True)
        self.assertEqual(child.returncode,0,child.stderr)
        self.assertTrue(json.loads(child.stdout)["coverage"]["currentCatalog"])
        failed=subprocess.run(command+["--revision","HEAD"],capture_output=True,text=True)
        self.assertNotEqual(failed.returncode,0)
        self.assertEqual(json.loads(failed.stdout)["error"]["code"],"arguments")

    def test_deterministic_idempotence_and_dirty_worktree(self):
        first=self.collect();before=digest_tree(self.root/"collected")
        self.f.write("ports/alpha/vcpkg.json","not JSON; uncommitted")
        self.f.write("ports/dirty/vcpkg.json",{"name":"dirty","version":"1"})
        again=self.collect();self.assertFalse(again["changed"])
        self.assertEqual(before,digest_tree(self.root/"collected"))
        second=self.collect(out="second")
        self.assertEqual(first["collectionId"],second["collectionId"])
        self.assertEqual(before,digest_tree(self.root/"second"))

    def test_git_replace_does_not_change_pinned_view(self):
        self.f.write("ports/alpha/vcpkg.json",dict(self.f.alpha,description="replacement view"))
        new=self.f.commit()
        self.f.git("replace",self.f.revision,new)
        self.collect()
        self.assertEqual(self.records()[0]["description"],"Alpha library")
        self.assertEqual(self.records()[0]["provenance"]["commit"],self.f.revision)

    def test_bad_current_documents_are_explicit_partial_and_strict_refuses(self):
        self.f.write("ports/broken/vcpkg.json",'{"name":"broken","name":"other","version":"1"}')
        self.f.write("ports/missing/README","missing metadata\n")
        self.f.write("ports/wrong/vcpkg.json",{"name":"somebody-else","version":"1"})
        self.f.write("ports/dual/vcpkg.json",{"name":"dual","version":"1"})
        self.f.write("ports/dual/CONTROL","Source: dual\nVersion: 1\n")
        revision=self.f.commit();result=self.collect(revision=revision)
        self.assertFalse(result["coverage"]["currentCatalog"])
        self.assertEqual((result["counts"]["portDirectories"],result["counts"]["records"],result["counts"]["failures"]),(6,2,4))
        with self.assertRaisesRegex(catalog.CatalogError,"incomplete"):
            self.collect(out="strict",revision=revision,require_complete_current=True)
        self.assertFalse((self.root/"strict").exists())

    def test_history_duplicate_baseline_and_known_types(self):
        self.f.write("versions/a-/alpha.json",{"versions":[{"version":"1","git-tree":"3"*40},{"version":"1","git-tree":"4"*40}]})
        baseline={"default":{"alpha":{"baseline":"different"},"bravo":{"baseline":"1.0","port-version":2},"orphan":{"baseline":"1"}}}
        self.f.write("versions/baseline.json",baseline)
        data=deepcopy(self.f.alpha);data["dependencies"]=[{"name":"zlib","host":"yes"}]
        self.f.write("ports/alpha/vcpkg.json",data)
        result=self.collect(revision=self.f.commit())
        self.assertFalse(result["coverage"]["currentCatalog"])
        failures=self.report()["failures"]
        self.assertTrue(any("duplicate historical" in x["message"] for x in failures))
        self.assertTrue(any("host must be boolean" in x["message"] for x in failures))
        self.assertTrue(any("orphan" in x["message"] for x in failures))

    def test_symlink_metadata_and_unknown_extensions(self):
        oid=self.f.git("hash-object","-w","--stdin",input="../alpha/vcpkg.json")
        self.f.git("update-index","--add","--cacheinfo",f"120000,{oid},ports/link/vcpkg.json")
        self.f.git("commit","-q","-m","link fixture")
        revision=self.f.git("rev-parse","HEAD")
        result=self.collect(revision=revision)
        self.assertEqual(result["counts"]["records"],2)
        self.assertTrue(any("regular Git blob" in x["message"] for x in self.report()["failures"]))

    def test_rejection_preserves_existing_and_budgets(self):
        self.collect();before=digest_tree(self.root/"collected")
        self.f.write("ports/alpha/vcpkg.json",dict(self.f.alpha,description="changed"));new=self.f.commit()
        with self.assertRaises(catalog.CatalogError):self.collect(revision=new)
        self.assertEqual(before,digest_tree(self.root/"collected"))
        for bounds in [{"maxEntries":1},{"maxBlobBytes":4},{"maxTotalBlobBytes":4},{"maxOutputBytes":4},{"maxVersions":1},{"maxRecordBytes":4}]:
            with self.assertRaises(catalog.CatalogError):self.collect(bounds=bounds)
            self.assertEqual(before,digest_tree(self.root/"collected"))
        with self.assertRaises(catalog.CatalogError):self.collect(revision="HEAD")
        with self.assertRaises(catalog.CatalogError):self.collect(bounds={"maxBlobBytes":2**100})
        with self.assertRaises(catalog.CatalogError):collector.parse(b'{"x":"\\ud800"}',"bad unicode")

    def test_concurrent_target_never_replaced(self):
        original=catalog._rename_snapshot_exclusive
        def concurrent(staging,out):
            out.mkdir();(out/"user.txt").write_text("keep")
            return original(staging,out)
        with patch.object(catalog,"_rename_snapshot_exclusive",concurrent):
            with self.assertRaises(catalog.CatalogError):self.collect()
        self.assertEqual((self.root/"collected/user.txt").read_text(),"keep")
        self.assertFalse(list(self.root.glob(".collected.staging-*")))


if __name__ == "__main__":
    parser=argparse.ArgumentParser();parser.add_argument("--git",default="git");parser.add_argument("--json-out",type=Path)
    args=parser.parse_args();GIT=args.git
    result=unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(CollectorTests))
    if args.json_out:
        args.json_out.write_text(json.dumps({"format":"cx-vcpkg-collector-tests/1","ok":result.wasSuccessful(),
            "tests":result.testsRun,"failures":len(result.failures),"errors":len(result.errors)},indent=2)+"\n")
    raise SystemExit(0 if result.wasSuccessful() else 1)
