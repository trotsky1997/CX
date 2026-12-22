#!/usr/bin/env python3
"""Check builtin-Cpp2 bootstrap boundaries without rebuilding either compiler.

Fixtures exercise verification only and never pretend to compile. Optional real
SDK/source/receipt arguments recheck existing native build artifacts read-only.
"""
import argparse
import copy
import json
import os
from pathlib import Path
import runpy
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
API = runpy.run_path(str(ROOT / "tools/verify_host.py"))
SELF = runpy.run_path(str(ROOT / "tools/self_host.py"))
sha = API["digest"]
OPTIONS = None
HEADERS = ("cpp2util.h", "cpp2regex.h", "cpp2taylor.h", "cpp2ad_stack.h", "cpp2regex.h2", "cpp2taylor.h2")
LABEL = "sdk/frontends/cpp2/source/cppfront.cpp"


def put(path, content):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(content if isinstance(content, bytes) else content.encode())
    return path


def encoded(value):
    return (json.dumps(value, sort_keys=True) + "\n").encode()


def pin(path):
    return dict(path=str(path.resolve()), sha256=sha(path))


class Fixture:
    def __init__(self, root, win=False):
        self.root = root
        self.host = "windows" if win else "linux"
        suffix = ".exe" if win else ""
        self.exe = "cppfront" + suffix
        self.source = root / "compiler-source"
        self.workspace = root / "workspace"
        self.sdk = root / "output/stage1"
        for name in ("cx.toml", "sdk/packages/cpp2/cx.toml", "sdk/runtime/a.hpp",
                     "sdk/libstdcxx/cxlib/vector", "dev/src/main.cpp", "dev/cppgm.cpp",
                     "dev/cxc.cpp", "dev/cxc.manifest", "dev/cxc_platform.h"):
            put(self.source / name, name)
        base = self.source / "sdk/frontends/cpp2"
        for name in ("LICENSE", "source/cppfront.cpp", "source/nested/data.custom", *("include/" + n for n in HEADERS)):
            put(base / name, "fixture source " + name)
        source = dict(schema="cxc.cpp2.source.v1", language="cx.cpp2/1", revision="3" * 40,
                      files={p.relative_to(base).as_posix(): sha(p) for p in base.rglob("*") if p.is_file()})
        put(base / "source.json", encoded(source))
        shutil.copytree(self.source, self.workspace)
        self.cx = put(root / ("producer/cx" + suffix), b"actual fixture CX file")
        self.compiler = put(root / ("producer/sdk/bin/cxc" + suffix), b"actual fixture CXC file")
        self.frontend = put(root / ("producer/sdk/libexec/gcc/17/cc1plus" + suffix), b"actual fixture hosted frontend")
        self.object = put(self.workspace / ".cx/target.o", b"fixture target object")
        self.product = put(self.workspace / (".cx/" + self.exe), b"fixture target program")
        files = {"libexec/cxc/" + self.exe: sha(self.product)}
        put(self.sdk / ("libexec/cxc/" + self.exe), self.product.read_bytes()).chmod(0o755)
        for name in HEADERS:
            dest = "include/cxc/cpp2/" + name
            files[dest] = sha(put(self.sdk / dest, (base / "include" / name).read_bytes()))
        dest = "share/cxc/licenses/cppfront-LICENSE"
        files[dest] = sha(put(self.sdk / dest, (base / "LICENSE").read_bytes()))
        recipe = dict(schema="cxc.cpp2.recipe.v1", sourceSha256=sha(base / "source.json"),
                      recipeSha256=sha(self.source / "sdk/packages/cpp2/cx.toml"), flags=list(API["FLAGS"]))
        self.component = dict(schema="cxc.cpp2.v1", language=source["language"], revision=source["revision"],
                              sourceSha256=recipe["sourceSha256"], version="0.1.0", build=recipe,
                              executable="libexec/cxc/" + self.exe, include="include/cxc/cpp2", files=files)
        self.index = dict(schema="cxc.sdk.v1", version="0.1.0", host=self.host, files=dict(files))
        self.save()
        driver = put(self.sdk / ("bin/cxc" + suffix), b"rebuilt fixture driver")
        command = [str(self.cx), "build", "--workspace", "--compiler", "cxc", "--release", "--offline", "--rebuild", "--json", "-j", "1"]
        self.build = dict(cx=sha(self.cx), producer=sha(self.compiler), frontend=sha(self.frontend),
                          command=command, cached=0, flags=list(API["FLAGS"]),
                          products={self.exe: sha(self.product), "cxc" + suffix: sha(driver)},
                          objects=[dict(name="cxc-cpp2/" + LABEL, source=LABEL,
                                        sourceSha256=sha(self.workspace / LABEL), sha256=sha(self.object))])
        self.receipt = dict(schema="cxc.cpp2.build-receipt.v1", mode="cx-workspace", recipe=recipe,
                            tools=dict(cx=pin(self.cx), compiler=pin(self.compiler), frontend=pin(self.frontend)),
                            source=pin(self.workspace / LABEL), object=pin(self.object), product=pin(self.product),
                            directory=str(self.workspace / "sdk/frontends/cpp2/source"),
                            commands=dict(invocation=command,
                                compile=[str(self.compiler), *API["FLAGS"], "-O2", "-c", "cppfront.cpp", "-o", str(self.object)],
                                link=[str(self.compiler), str(self.object), "-o", str(self.product) + ".pending"]))

    def save(self):
        put(self.sdk / "share/cxc/cpp2.json", encoded(self.component))
        self.index["files"]["share/cxc/cpp2.json"] = sha(self.sdk / "share/cxc/cpp2.json")
        put(self.sdk / "share/cxc/sdk.json", encoded(self.index))

    def verify(self, receipt=None, **options):
        return API["verify_cpp2_receipt"](self.receipt if receipt is None else receipt,
            self.sdk, self.index, self.host, self.build, self.source, **options)

    def windows_receipt(self, drive="R"):
        """Only rewrite temporary fixture metadata, never a real captured receipt."""
        receipt = copy.deepcopy(self.receipt)
        def wire(value, slash="\\"):
            relative = Path(value).relative_to(self.root).parts
            return drive + ":" + slash + slash.join(relative)
        for item in [*receipt["tools"].values(), *(receipt[n] for n in ("source", "object", "product"))]:
            item["path"] = wire(item["path"])
        receipt["directory"] = wire(receipt["directory"], "/")
        for name, values in receipt["commands"].items():
            receipt["commands"][name] = [wire(value, "\\" if name == "invocation" else "/")
                                         if Path(value).is_absolute() else value for value in values]
        self.build["command"] = list(receipt["commands"]["invocation"])
        return receipt


class Boundaries(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="CX builtin bootstrap ")
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve()
        self.f = Fixture(self.root, os.name == "nt")

    def test_valid_live_receipt_and_windows_layout(self):
        self.f.verify()
        Fixture(self.root / "other-platform", os.name != "nt").verify()

    def test_seed_can_omit_builtin_but_final_cannot(self):
        empty = self.root / "seed"
        empty.mkdir()
        index = dict(host="linux", version="0.1.0", files={})
        self.assertIsNone(API["verify_cpp2_component"](empty, index, "linux", allow_missing=True))
        with self.assertRaises((ValueError, OSError)):
            API["verify_cpp2_component"](empty, index, "linux")
        put(empty / "libexec/cxc/cppfront", b"partial")
        with self.assertRaises((ValueError, OSError)):
            API["verify_cpp2_component"](empty, index, "linux", allow_missing=True)

    def test_source_fingerprint_includes_all_cpp2_extensions_and_license(self):
        before = API["source_fingerprint"](self.f.source, "cxc")
        for name in ("LICENSE", "include/cpp2regex.h2", "source/nested/data.custom"):
            with self.subTest(name=name):
                path = self.f.source / "sdk/frontends/cpp2" / name
                data = path.read_bytes()
                path.write_bytes(data + b"mutation")
                self.assertNotEqual(before, API["source_fingerprint"](self.f.source, "cxc"))
                path.write_bytes(data)
        self.assertEqual(before, API["source_fingerprint"](self.f.source, "cxc"))

    def test_source_fingerprint_rejects_directory_symlink(self):
        alias = self.f.source / "sdk/frontends/cpp2/alias"
        try:
            alias.symlink_to(self.f.source / "sdk/frontends/cpp2/include", target_is_directory=True)
        except OSError as error:
            self.skipTest(str(error))
        with self.assertRaises(ValueError):
            API["source_fingerprint"](self.f.source, "cxc")

    def test_live_tool_source_object_and_product_changes_are_rejected(self):
        for path in (self.f.cx, self.f.compiler, self.f.frontend, self.f.workspace / LABEL, self.f.object, self.f.product):
            with self.subTest(path=path.name):
                body = path.read_bytes()
                path.write_bytes(body + b"changed")
                with self.assertRaises(ValueError):
                    self.f.verify()
                path.write_bytes(body)

    def test_missing_receipt_rejected(self):
        with self.assertRaises(ValueError):
            API["verify_cpp2_receipt"](None, self.f.sdk, self.f.index, self.f.host, self.f.build)

    def test_forged_receipt_hashes_and_joint_binding_rejected(self):
        for field in ("cx", "compiler", "frontend"):
            with self.subTest(tool=field):
                receipt = copy.deepcopy(self.f.receipt)
                receipt["tools"][field]["sha256"] = "0" * 64
                with self.assertRaises(ValueError):
                    self.f.verify(receipt)
        for field in ("cx", "producer", "frontend"):
            with self.subTest(proof=field):
                old = self.f.build[field]
                self.f.build[field] = "0" * 64
                with self.assertRaises(ValueError):
                    self.f.verify()
                self.f.build[field] = old

    def test_missing_or_other_target_object_rejected(self):
        for change in (lambda b: b.update(objects=[]),
                       lambda b: b["objects"][0].update(name="unrelated/" + LABEL),
                       lambda b: b["objects"][0].update(sha256="0" * 64),
                       lambda b: b["products"].update({self.f.exe: "0" * 64})):
            original = copy.deepcopy(self.f.build)
            change(self.f.build)
            with self.assertRaises(ValueError):
                self.f.verify()
            self.f.build = original

    def test_compile_and_link_commands_must_name_real_inputs(self):
        changes = [lambda r: r["commands"]["compile"].remove("-O2"),
                   lambda r: r["commands"]["compile"].remove(API["FLAGS"][2]),
                   lambda r: r["commands"]["compile"].append("-std=c++23"),
                   lambda r: r["commands"]["compile"].remove("cppfront.cpp"),
                   lambda r: r["commands"]["link"].remove(str(self.f.object)),
                   lambda r: r["commands"]["link"].__setitem__(-1, str(self.f.object)),
                   lambda r: r["commands"].update(invocation=[str(self.f.cx), "build"])]
        for i, change in enumerate(changes):
            with self.subTest(change=i):
                receipt = copy.deepcopy(self.f.receipt)
                change(receipt)
                with self.assertRaises(ValueError):
                    self.f.verify(receipt)

    def test_sdk_and_component_main_binding_required(self):
        original = self.f.index["files"]["share/cxc/cpp2.json"]
        self.f.index["files"]["share/cxc/cpp2.json"] = "0" * 64
        with self.assertRaises(ValueError):
            self.f.verify()
        self.f.index["files"]["share/cxc/cpp2.json"] = original
        self.f.component["version"] = "another"
        self.f.save()
        with self.assertRaises(ValueError):
            self.f.verify()

    def test_same_sdk_hash_update_cannot_hide_changed_source_or_recipe(self):
        self.f.component["build"]["recipeSha256"] = "0" * 64
        self.f.save()
        with self.assertRaises(ValueError):
            self.f.verify()

    def test_payload_cannot_embed_producer_receipts(self):
        original = copy.deepcopy(self.f.component["build"])
        for recipe in (None, [], {**original, "compilerSha256": "0" * 64}):
            with self.subTest(recipe=recipe):
                self.f.component["build"] = recipe
                self.f.save()
                with self.assertRaises(ValueError):
                    self.f.verify()

    def test_nested_source_header_and_unlisted_file_rejected(self):
        path = self.f.workspace / "sdk/frontends/cpp2/include/cpp2regex.h2"
        body = path.read_bytes()
        path.write_bytes(body + b"changed")
        with self.assertRaises(ValueError):
            self.f.verify()
        path.write_bytes(body)
        put(path.parent / "unlisted.h2", b"new")
        with self.assertRaises(ValueError):
            self.f.verify()

    def test_receipt_does_not_follow_symlink(self):
        alias = self.root / "aliased-object"
        try:
            alias.symlink_to(self.f.object)
        except OSError as error:
            self.skipTest(str(error))
        receipt = copy.deepcopy(self.f.receipt)
        receipt["object"]["path"] = str(alias)
        with self.assertRaises(ValueError):
            self.f.verify(receipt)

    def test_compiler_tree_includes_both_cpp2_manifests(self):
        before = API["compiler_tree"](self.f.sdk, self.f.host)
        for name in ("share/cxc/cpp2.json", "share/cxc/sdk.json"):
            with self.subTest(name=name):
                path = self.f.sdk / name
                body = path.read_bytes()
                path.write_bytes(body + b"\n")
                self.assertNotEqual(before, API["compiler_tree"](self.f.sdk, self.f.host))
                path.write_bytes(body)
        self.assertEqual(before, API["compiler_tree"](self.f.sdk, self.f.host))

    def test_compiler_stage_checks_receipt_before_promotion(self):
        out = self.f.sdk.parent
        evidence = {**self.f.build, "cpp2": self.f.receipt}
        put(out / "bootstrap.json", encoded(dict(schema="cxc.bootstrap.v2", stages=[evidence])))
        dest = self.root / "destination"
        dest.mkdir()
        options = argparse.Namespace(jobs=1)
        verification = SELF["verification"]
        with patch.object(SELF["subprocess"], "run", return_value=subprocess.CompletedProcess([], 0)), \
             patch.dict(verification, verify_hosted=lambda *a, **kw: None):
            proof = SELF["compiler_stage"](self.f.source, self.f.cx, self.f.compiler, out, dest, options)
        self.assertTrue((dest / "lib/cxc/libexec/cxc" / self.f.exe).is_file())
        self.assertEqual(proof["compilerTree"], API["compiler_tree"](dest / "lib/cxc", self.f.host))

    def test_compiler_stage_does_not_promote_bad_receipt(self):
        evidence = {**self.f.build, "cpp2": copy.deepcopy(self.f.receipt)}
        evidence["cpp2"]["tools"]["cx"]["sha256"] = "0" * 64
        put(self.f.sdk.parent / "bootstrap.json", encoded(dict(schema="cxc.bootstrap.v2", stages=[evidence])))
        dest = self.root / "destination"
        dest.mkdir()
        with patch.object(SELF["subprocess"], "run", return_value=subprocess.CompletedProcess([], 0)), \
             patch.dict(SELF["verification"], verify_hosted=lambda *a, **kw: None), self.assertRaises(ValueError):
            SELF["compiler_stage"](self.f.source, self.f.cx, self.f.compiler, self.f.sdk.parent, dest, argparse.Namespace(jobs=1))
        self.assertTrue(self.f.sdk.is_dir())
        self.assertFalse((dest / "lib").exists())

    def test_cx_only_final_sdk_requires_builtin_after_copy(self):
        suffix = ".exe" if os.name == "nt" else ""
        def transport(command, **kwargs):
            self.assertEqual(Path(command[3]), self.f.sdk)
            shutil.copytree(command[3], command[4])
            return subprocess.CompletedProcess(command, 0)
        target = self.root / "cx-only"
        target.mkdir()
        with patch.object(SELF["subprocess"], "run", side_effect=transport):
            SELF["copy_compiler_sdk"](self.f.sdk / ("bin/cxc" + suffix), target)
        self.assertTrue((target / "lib/cxc/libexec/cxc" / self.f.exe).is_file())
        (self.f.sdk / "libexec/cxc" / self.f.exe).unlink()
        bad = self.root / "bad-cx-only"
        bad.mkdir()
        with patch.object(SELF["subprocess"], "run", side_effect=transport), self.assertRaises((ValueError, OSError)):
            SELF["copy_compiler_sdk"](self.f.sdk / ("bin/cxc" + suffix), bad)


class ExistingArtifacts(unittest.TestCase):
    def test_canonical_source_fingerprint(self):
        if not OPTIONS.cxc_source:
            self.skipTest("no canonical CXC checkout requested")
        bootstrap = runpy.run_path(str(OPTIONS.cxc_source / "sdk/bootstrap.py"))
        self.assertEqual(API["source_fingerprint"](OPTIONS.cxc_source, "cxc"),
                         bootstrap["source_fingerprint"](OPTIONS.cxc_source))

    def test_real_current_sdk_and_live_receipts(self):
        if not OPTIONS.sdk or not OPTIONS.receipts:
            self.skipTest("no existing SDK/receipt requested")
        sdk = OPTIONS.sdk.resolve(strict=True)
        index = json.loads((sdk / "share/cxc/sdk.json").read_bytes())
        API["verify_hosted"](sdk, index, OPTIONS.host, OPTIONS.cxc_source)
        loaded = json.loads(OPTIONS.receipts.read_bytes())
        rows = [loaded] if loaded.get("schema") == "cxc.cpp2.build-receipt.v1" else [r["receipt"] for r in loaded["receipts"]]
        for i, receipt in enumerate(rows):
            with self.subTest(receipt=i):
                exe = "cppfront" + (".exe" if OPTIONS.host == "windows" else "")
                build = dict(cx=receipt["tools"]["cx"]["sha256"], producer=receipt["tools"]["compiler"]["sha256"],
                    frontend=receipt["tools"]["frontend"]["sha256"], command=receipt["commands"]["invocation"],
                    products={exe:receipt["product"]["sha256"]}, objects=[dict(name="cxc-cpp2/"+LABEL, source=LABEL,
                    sourceSha256=receipt["source"]["sha256"], sha256=receipt["object"]["sha256"])])
                API["verify_cpp2_receipt"](receipt, sdk, index, OPTIONS.host, build, OPTIONS.cxc_source,
                                            windows_drives=OPTIONS.windows_drives)
                damaged = copy.deepcopy(receipt)
                damaged["commands"]["compile"].remove("-O2")
                with self.assertRaises(ValueError):
                    API["verify_cpp2_receipt"](damaged, sdk, index, OPTIONS.host, build, OPTIONS.cxc_source,
                                                windows_drives=OPTIONS.windows_drives)


@unittest.skipIf(os.name == "nt", "cross-path fixtures need the POSIX reader")
class WindowsDriveMapping(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="Cpp2 mapped drive ")
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve()
        self.f = Fixture(self.root, win=True)
        self.receipt = self.f.windows_receipt()
        self.drives = {"R": self.root}

    def verify(self, receipt=None, roots=None):
        return self.f.verify(self.receipt if receipt is None else receipt,
                             windows_drives=self.drives if roots is None else roots)

    def test_explicit_mapping_reads_both_separator_forms_and_missing_pending(self):
        before = encoded(self.receipt), encoded(self.f.build)
        self.assertFalse(Path(str(self.f.product) + ".pending").exists())
        self.verify()
        self.assertEqual(before, (encoded(self.receipt), encoded(self.f.build)))
        self.verify(roots={"r": self.root})

    def test_foreign_drive_never_implicitly_maps(self):
        with self.assertRaises(ValueError):
            self.f.verify(self.receipt)
        for roots in ({}, {"Q": self.root}):
            with self.subTest(roots=roots), self.assertRaises(ValueError):
                self.verify(roots=roots)

    def test_native_posix_paths_still_work_for_windows_artifacts(self):
        self.f.build["command"] = self.f.receipt["commands"]["invocation"]
        self.f.verify(windows_drives=self.drives)

    def test_raw_invocation_still_matches_proof_exactly(self):
        receipt = copy.deepcopy(self.receipt)
        receipt["commands"]["invocation"][0] = receipt["commands"]["invocation"][0].replace("\\", "/")
        with self.assertRaises(ValueError):
            self.verify(receipt)

    def test_pending_output_cannot_be_a_directory(self):
        Path(str(self.f.product) + ".pending").mkdir()
        with self.assertRaises(ValueError):
            self.verify()

    def test_unknown_unc_relative_and_escaping_paths_rejected(self):
        for value in ("Q:/producer/cx.exe", "R:producer/cx.exe", "\\producer\\cx.exe",
                      "\\\\server\\share\\cx.exe", "//server/share/cx.exe",
                      "R:/workspace/../producer/cx.exe", "R:/producer/./cx.exe",
                      "R:/producer/cx.exe:stream", "R:/producer/cx.exe "):
            with self.subTest(value=value):
                receipt = copy.deepcopy(self.receipt)
                receipt["tools"]["cx"]["path"] = value
                with self.assertRaises(ValueError):
                    self.verify(receipt)

    def test_invalid_missing_and_indirect_mapping_roots_rejected(self):
        alias = self.root / "alias"
        alias.symlink_to(self.root / "workspace", target_is_directory=True)
        for roots in ({"RR": self.root}, {"R": Path("relative")}, {"R": self.root / "missing"},
                      {"R": self.f.cx}, {"R": alias}, {"R": self.root, "r": self.root}, {"R": None}):
            with self.subTest(roots=str(roots)), self.assertRaises(ValueError):
                self.verify(roots=roots)

    def test_live_changes_and_missing_file_still_rejected(self):
        for path in (self.f.cx, self.f.compiler, self.f.frontend, self.f.workspace / LABEL,
                     self.f.object, self.f.product):
            with self.subTest(path=path):
                original = path.read_bytes()
                path.write_bytes(original + b"changed")
                with self.assertRaises(ValueError):
                    self.verify()
                path.write_bytes(original)
        receipt = copy.deepcopy(self.receipt)
        receipt["object"]["path"] += ".missing"
        with self.assertRaises(ValueError):
            self.verify(receipt)

    def test_aliases_in_fields_directory_and_commands_rejected(self):
        alias = self.root / "alias"
        alias.symlink_to(self.root / "workspace", target_is_directory=True)
        for change in (lambda r: r["source"].update(path=r["source"]["path"].replace("workspace", "alias")),
                       lambda r: r.update(directory=r["directory"].replace("workspace", "alias")),
                       lambda r: r["commands"]["compile"].__setitem__(0, r["commands"]["compile"][0].replace("producer", "producer/..\\producer")),
                       lambda r: r["commands"]["link"].append("Q:/missing.o"),
                       lambda r: r["commands"]["link"].__setitem__(-1, r["commands"]["link"][-1].replace("workspace", "alias"))):
            receipt = copy.deepcopy(self.receipt)
            change(receipt)
            with self.assertRaises(ValueError):
                self.verify(receipt)

    def test_mapped_workspace_source_tree_is_still_complete(self):
        path = self.f.workspace / "sdk/frontends/cpp2/source/nested/data.custom"
        path.write_bytes(path.read_bytes() + b"changed")
        with self.assertRaises(ValueError):
            self.verify()

    def test_cli_mapping_parser_rejects_bad_or_duplicate_drives(self):
        parsed = API["parse_windows_drives"](["r=" + str(self.root)])
        self.assertEqual(parsed, self.drives)
        for values in (["R="], ["RR=" + str(self.root)], ["R=" + str(self.root), "r=" + str(self.root)]):
            with self.subTest(values=values), self.assertRaises(ValueError):
                API["parse_windows_drives"](values)


def main():
    global OPTIONS
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cxc-source", type=Path)
    parser.add_argument("--sdk", type=Path)
    parser.add_argument("--host", choices=("linux", "windows"), default="windows" if os.name == "nt" else "linux")
    parser.add_argument("--receipts", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--windows-drive", action="append", metavar="DRIVE=ROOT")
    OPTIONS = parser.parse_args()
    try:
        OPTIONS.windows_drives = API["parse_windows_drives"](OPTIONS.windows_drive)
    except ValueError as error:
        parser.error(str(error))
    result = unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromModule(sys.modules[__name__]))
    if OPTIONS.json:
        OPTIONS.json.parent.mkdir(parents=True, exist_ok=True)
        OPTIONS.json.write_text(json.dumps(dict(format="cx.self-host-cpp2.tests/1", ok=result.wasSuccessful(),
            total=result.testsRun, failed=len(result.failures), errors=len(result.errors), skipped=len(result.skipped),
            source=str(OPTIONS.cxc_source) if OPTIONS.cxc_source else None,
            sdk=str(OPTIONS.sdk) if OPTIONS.sdk else None, receipts=str(OPTIONS.receipts) if OPTIONS.receipts else None,
            windowsDrives={k:str(v) for k,v in OPTIONS.windows_drives.items()} if OPTIONS.windows_drives is not None else None,
            failures=[dict(test=str(t),traceback=v) for t,v in result.failures+result.errors]),indent=2)+"\n",encoding="utf-8")
    return int(not result.wasSuccessful())


if __name__ == "__main__":
    raise SystemExit(main())
