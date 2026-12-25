"""Normal catalog/CPS command source tests. Authoring does not execute them."""
import argparse
import json
import pathlib
import subprocess
import tempfile
import unittest


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True)
    args = parser.parse_args()
    executable = str(pathlib.Path(args.cx).resolve())

    class CatalogCpsTools(unittest.TestCase):
        def setUp(self):
            self.temporary = tempfile.TemporaryDirectory()
            self.addCleanup(self.temporary.cleanup)
            self.root = pathlib.Path(self.temporary.name)

        def document(self, name, value):
            file = self.root / name
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_text(json.dumps(value, ensure_ascii=False), encoding="utf-8")
            return file

        def call(self, *arguments, success=True, structured=True):
            result = subprocess.run([executable, *map(str, arguments)], capture_output=True,
                                    text=True, timeout=20, cwd=self.root)
            if not success:
                self.assertNotEqual(result.returncode, 0)
                return result
            self.assertEqual(result.returncode, 0, result.stderr)
            return json.loads(result.stdout) if structured else result.stdout

        @staticmethod
        def record(identity, provider="p", name="alpha", version="1", dependencies=None):
            native = {"provider": provider, "registry": "r", "name": name, "version": version,
                      "revision": "declared-r1", "variant": "default"}
            return {"format": "cx-upstream-record/1", "id": identity, "identity": native,
                    "recordSha256": "caller-supplied-opaque-fixture-value",
                    "capability": "metadata-only", "package": {
                        "format": "cx-package/1", "id": identity, **native,
                        "dependencies": dependencies or []}}

        def view(self, name, records, snapshot="one"):
            return self.document(name, {"format": "cx-catalog-view/1", "manifest": {"snapshotId": snapshot},
                "coverage": {"provider": "p", "registry": "r", "complete": True}, "records": records})

        def test_shards_and_facets_preserve_native_sources(self):
            records = [self.record("a"), self.record("a2", version="2"), self.record("upper", provider="P"),
                       self.record("escaped", provider="p_2e"), self.record("dot", provider="p.")]
            source = self.view("catalog-view.json", records)
            settings = self.document("shards-request.json", {"maxRecordsPerShard": 1})
            destination = self.root / "split"
            result = self.call("registry", "catalog", "shards", "--catalog", source, "--request", settings, "--out", destination)
            self.assertTrue(result["written"])
            self.assertFalse(result["consumptionAllowed"])
            manifest = json.loads((destination / "catalog.json").read_text(encoding="utf-8"))
            self.assertEqual(manifest["format"], "cx-upstream-catalog/1")
            self.assertEqual(len(manifest["shards"]), 5)
            paths = [entry["path"] for entry in manifest["shards"]]
            self.assertEqual(len({name.casefold() for name in paths}), 5)
            restored = []
            for name in paths:
                restored.extend(json.loads(line) for line in (destination / name).read_text(encoding="utf-8").splitlines())
            self.assertEqual({row["id"]: row for row in restored}, {row["id"]: row for row in records})
            streamed = self.call("registry", "catalog", "search", "--catalog", destination, "--provider", "p", "--limit", 1, "--json")
            self.assertEqual(streamed["readMode"], "shard-stream")
            self.assertEqual(streamed["total"], 2)
            self.assertEqual(streamed["shards"]["skippedProvider"], 3)
            versions = self.call("registry", "catalog", "versions", "alpha", "--catalog", destination, "--provider", "p", "--json")
            self.assertEqual([row["identity"]["version"] for row in versions["records"]], ["1", "2"])
            self.assertEqual(versions["records"][0]["identity"]["revision"], "declared-r1")
            dependencies = self.call("registry", "catalog", "dependencies", "alpha", "--catalog", destination, "--provider", "p", "--json")
            self.assertEqual(dependencies["returned"], 2)
            self.assertFalse(dependencies["consumptionAllowed"])
            search = self.call("pkg", "search", "alpha", "--catalog", destination, "--provider", "p", "--json")
            self.assertEqual(len(search["packages"]), 2)
            self.assertEqual(search["catalogRead"]["skippedProvider"], 3)
            for entry in manifest["shards"]:
                if entry["provider"] == "P":
                    (destination / entry["path"]).unlink()
            selected = self.call("registry", "catalog", "search", "--catalog", destination, "--provider", "p", "--json")
            self.assertTrue(selected["ok"])
            first_native = next(entry for entry in manifest["shards"] if entry["provider"] == "p")
            (destination / first_native["path"]).unlink()
            failure = self.call("registry", "catalog", "search", "--catalog", destination, "--provider", "p", "--json", success=False)
            partial = json.loads(failure.stdout)
            self.assertFalse(partial["ok"])
            self.assertEqual(partial["shards"]["missing"], 1)
            self.assertEqual(partial["errors"][0]["code"], "catalog_shard_missing")
            self.assertEqual(partial["total"], 1)
            facets = self.call("registry", "catalog", "facets", "--catalog", source, "--limit", 100)
            self.assertEqual(facets["matchedRecords"], 5)
            self.assertEqual(facets["total"], 4)
            self.assertFalse(facets["consumptionAllowed"])
            self.call("registry", "catalog", "shards", "--catalog", source, "--out", destination, success=False)

        def test_page_continuation_and_transitive_both_directions(self):
            records = [self.record("a", name="alpha", dependencies=["beta"]),
                       self.record("b", name="beta", dependencies=["gamma"]),
                       self.record("c", name="gamma"), self.record("other", provider="q", name="beta")]
            source = self.view("catalog-view.json", records)
            first = self.call("registry", "catalog", "page", "--catalog", source, "--limit", 2)
            self.assertIsNotNone(first["nextCursor"])
            previous = self.document("first-page.json", first)
            continuation = self.document("continue.json", {"cursorFile": str(previous)})
            second = self.call("registry", "catalog", "page", "--catalog", source, "--limit", 2, "--request", continuation)
            first_ids = {row["id"] for row in first["records"]}
            second_ids = {row["id"] for row in second["records"]}
            self.assertFalse(first_ids & second_ids)
            self.assertEqual(first_ids | second_ids, {"a", "b", "c", "other"})
            self.assertIsNone(second["nextCursor"])
            forward = self.call("registry", "catalog", "transitive", "--catalog", source, "--provider", "p", "--registry", "r", "--id", "a")
            self.assertEqual(forward["nodeBudget"]["visited"], 3)
            request = self.document("dependents.json", {"direction": "dependents"})
            reverse = self.call("registry", "catalog", "transitive", "--catalog", source, "--provider", "p", "--registry", "r", "--id", "c", "--request", request)
            self.assertEqual(reverse["nodeBudget"]["visited"], 3)
            self.assertEqual(len(reverse["edges"]), 2)
            self.assertFalse(reverse["consumptionAllowed"])

        def test_timeline_from_the_actual_history_command(self):
            before = self.view("before.json", [self.record("a")], "one")
            after = self.view("after.json", [], "two")
            observations = self.document("observations.json", {"observations": [
                {"from": str(before), "scope": "p/r/current", "complete": True, "observedAt": "2026-01-01T00:00:00Z"},
                {"from": str(after), "scope": "p/r/current", "complete": True, "observedAt": "2026-01-02T00:00:00Z"}]})
            history = self.root / "history.json"
            self.call("registry", "catalog", "history", "--request", observations, "--out", history)
            result = self.call("registry", "catalog", "timeline", "alpha", "--provider", "p", "--registry", "r", "--from", history)
            self.assertEqual(result["format"], "cx-catalog-timeline/1")
            self.assertEqual([entry["kind"] for entry in result["events"]], ["added", "withdrawn"])
            self.assertEqual(result["attributes"], "latest-record")

        def test_provider_summary_and_local_export_use_canonical_records(self):
            one = self.view("one.json", [self.record("p-one", provider="p,one")])
            two = self.view("two.json", [self.record("p-two", provider="p-two")], snapshot="two")
            result = self.call("registry", "catalog", "provider-summary", "--catalog", one, "--catalog", two)
            self.assertTrue(result["ok"])
            self.assertEqual({row["provider"] for row in result["groups"]}, {"p,one", "p-two"})
            self.assertFalse(result["consumptionAllowed"])
            target = self.root / "selected.csv"
            text = self.call("registry", "catalog", "local-export", "--catalog", one, "--catalog", two, "--out", target, structured=False)
            self.assertEqual(target.read_text(), text)
            self.assertIn('"p,one"', text)
            limited = self.call("registry", "catalog", "local-export", "--catalog", one, "--catalog", two,
                                "--format", "jsonl", "--limit", 1, "--json")
            self.assertEqual(limited["record_count"], 1)
            self.assertTrue(limited["query"]["truncated"])

        def test_cps_install_manifest_is_a_declared_plan(self):
            source = self.document("install.json", {"package": "Explicit", "version": "1", "prefix": "destination",
                "descriptor": "lib/cps/Explicit.cps", "artifacts": [
                    {"source": "staged/Explicit.cps", "destination": "lib/cps/Explicit.cps", "kind": "base"},
                    {"source": "staged/Explicit.so", "destination": "lib/Explicit.so", "kind": "runtime", "component": "main"}]})
            report = self.call("interop", "cps", "install-manifest", "--from", source)
            self.assertEqual(report["format"], "cx-cps-install-manifest/1")
            self.assertFalse(report["materialized"])
            self.assertEqual([row["kind"] for row in report["files"]], ["base", "runtime"])
            self.assertFalse((self.root / "destination").exists())

        def test_cps_version_expression_and_catalog_usage_normal_entries(self):
            prefix, inputs = self.cps_inputs()
            resolution = self.call("interop", "cps", "link-usage", *inputs, "--component", "headers", "--version", ">=1.0 && <2.0")
            self.assertEqual(resolution["format"], "cx-cps-link-usage/1")
            self.assertIn((prefix / "include").as_posix(), [pathlib.Path(value).as_posix() for value in resolution["public"]["usage"]["includes"]])
            usage = self.call("interop", "cps", "catalog-usage", *inputs, "--component", "headers", "--registry", "local-only", "--snapshot", "one")
            self.assertFalse(usage["consumptionAllowed"])
            self.assertEqual(len(usage["records"]), 1)
            self.assertFalse(usage["records"][0]["material"]["available"])
            self.assertEqual(usage["records"][0]["material"]["kind"], "metadata-only")

        def cps_inputs(self):
            prefix = self.root / "SDK With Spaces"
            common = {"cps_version": "0.15", "cps_path": "@prefix@/cps", "version": "1.0.0"}
            support = self.document("SDK With Spaces/cps/Support.cps", {**common, "name": "Support",
                "components": {"base": {"type": "interface", "includes": ["@prefix@/support/include"]}}})
            demo = self.document("SDK With Spaces/cps/Demo.cps", {**common, "name": "Demo", "requires": {"Support": {}},
                "default_components": ["headers"], "components": {
                    "headers": {"type": "interface", "requires": ["Support:base"],
                                "includes": ["@prefix@/include"], "definitions": {"*": ["DEMO=1"]}},
                    "runtime": {"type": "dylib", "location": "@prefix@/lib/libDemo.so"},
                    "other_runtime": {"type": "dylib", "location": "@prefix@/other/libDemo.so"}}})
            platform = self.document("platform.json", {"kernel": "linux", "isa": "x86_64"})
            return prefix, ["--from", demo, "--package-file", support, "--platform", platform]

        def test_cps_runtime_plan_graph_and_cmake_use_real_resolution(self):
            prefix, inputs = self.cps_inputs()
            stage = self.root / "stage"
            runtime = self.call("interop", "cps", "runtime-plan", *inputs, "--component", "runtime", "--destination", stage)
            self.assertEqual(runtime["format"], "cx-cps-runtime-plan/1")
            self.assertFalse(runtime["copied"])
            self.assertFalse(runtime["executed"])
            self.assertEqual(len(runtime["files"]), 1)
            self.assertEqual(pathlib.Path(runtime["files"][0]["destination"]).name, "libDemo.so")
            self.assertFalse(stage.exists())
            graph = self.call("interop", "cps", "graph", *inputs, "--component", "headers")
            self.assertEqual(graph["format"], "cx.cps.dependency-graph/1")
            self.assertEqual(len(graph["nodes"]), 2)
            self.assertEqual(len(graph["edges"]), 1)
            target_file = self.root / "DemoTargets.cmake"
            cmake = self.call("interop", "cps", "cmake", *inputs, "--component", "headers", "--cmake-target", "Demo::Headers",
                              "--install-prefix", prefix, "--prefix-from-include", prefix.name, "--out", target_file, "--json")
            self.assertEqual(cmake["format"], "cx-cps-cmake-consumer/1")
            self.assertEqual(target_file.read_text(encoding="utf-8"), cmake["cmake"])
            self.assertIn("Demo::Headers", cmake["cmake"])
            self.assertIn("INTERFACE_INCLUDE_DIRECTORIES", cmake["cmake"])
            self.assertIn("DEMO=1", cmake["cmake"])
            self.assertIn("${_cx_cps_prefix}/include", cmake["cmake"])
            self.call("interop", "cps", "runtime-plan", *inputs, "--component", "runtime", "--component", "other_runtime",
                      "--destination", stage, success=False)
            self.call("interop", "cps", "cmake", *inputs, "--component", "runtime", "--cmake-target", "Demo::Runtime", success=False)

        def test_explicit_local_runtime_stage_and_replacement(self):
            prefix, inputs = self.cps_inputs()
            source = prefix / "lib" / "libDemo.so"
            source.parent.mkdir(parents=True, exist_ok=True)
            source.write_bytes(b"explicit runtime fixture\x00one")
            destination = self.root / "stage" / "runtime"
            result = self.call("interop", "cps", "stage", *inputs, "--component", "runtime", "--destination", destination)
            self.assertEqual(result["format"], "cx-cps-runtime-stage/1")
            self.assertTrue(result["ok"])
            self.assertFalse(result["executed"])
            self.assertEqual(result["copiedFiles"], 1)
            self.assertEqual(result["files"][0]["status"], "copied")
            self.assertEqual((destination / "libDemo.so").read_bytes(), b"explicit runtime fixture\x00one")
            self.call("interop", "cps", "stage", *inputs, "--component", "runtime", "--destination", destination, success=False)
            source.write_bytes(b"explicit replacement fixture\x00two")
            result = self.call("interop", "cps", "runtime-stage", *inputs, "--component", "runtime", "--destination", destination, "--replace")
            self.assertTrue(result["ok"])
            self.assertEqual((destination / "libDemo.so").read_bytes(), b"explicit replacement fixture\x00two")
            self.call("interop", "cps", "stage", *inputs, "--component", "runtime", "--destination", source.parent, "--replace", success=False)
            self.assertEqual(source.read_bytes(), b"explicit replacement fixture\x00two")
            self.call("interop", "cps", "stage", *inputs, "--component", "runtime", success=False)

        def test_completion_retains_provider_version_and_variant_identity(self):
            records = [self.record("one"), self.record("two", version="2"), self.record("other", provider="q")]
            source = self.view("completion.json", records)
            report = self.call("registry", "catalog", "complete", "AL", "--catalog", source, "--limit", 10)
            self.assertEqual({row["id"] for row in report["items"]}, {"one", "two", "other"})
            self.assertFalse(report["consumptionAllowed"])
            only = self.call("registry", "catalog", "complete", "al", "--catalog", source, "--provider", "p", "--version", "2")
            self.assertEqual([row["id"] for row in only["items"]], ["two"])

        def test_offline_plan_drives_real_record_id_shard_selection(self):
            source = self.view("offline-source.json", [self.record("one"), self.record("two")])
            settings = self.document("offline-settings.json", {"maxRecordsPerShard": 1, "indexRecordIds": True})
            destination = self.root / "offline-shards"
            self.call("registry", "catalog", "shards", "--catalog", source, "--request", settings, "--out", destination)
            manifest = json.loads((destination / "catalog.json").read_text(encoding="utf-8"))
            for shard in manifest["shards"]:
                if shard["recordIds"] == ["two"]:
                    (destination / shard["path"]).unlink()
            planned = self.call("registry", "catalog", "offline-plan", "--catalog", destination, "--id", "one", "--provider", "p")
            self.assertTrue(planned["complete"])
            self.assertTrue(planned["plans"][0]["inventoryOnly"])
            self.assertFalse(planned["plans"][0]["recordsRead"])
            actual = self.call("registry", "catalog", "search", "--catalog", destination, "--id", "one", "--provider", "p", "--json")
            self.assertEqual(actual["returned"], 1)
            self.assertEqual(actual["shards"]["skippedRecordId"], 1)
            missing = self.call("registry", "catalog", "offline-plan", "--catalog", destination, "--id", "two", success=False)
            self.assertEqual(len(json.loads(missing.stdout)["plans"][0]["missingShards"]), 1)

        def test_cmake_target_and_relocatable_usage_consume_real_cps(self):
            prefix, inputs = self.cps_inputs()
            output = self.root / "DemoTargets.cmake"
            report = self.call("interop", "cps", "cmake-target", *inputs, "--component", "runtime", "--cmake-target", "Demo::Runtime", "--out", output, "--json")
            self.assertIn("add_library(Demo::Runtime SHARED IMPORTED)", report["cmake"])
            self.assertIn("IMPORTED_LOCATION", report["cmake"])
            self.assertEqual(output.read_text(encoding="utf-8"), report["cmake"])
            self.assertFalse(report["executed"])
            relocated = self.call("interop", "cps", "relocatable-usage", *inputs, "--component", "headers", "--install-prefix", prefix)
            self.assertIn("@prefix@/include", relocated["usage"]["includes"])
            self.assertFalse(relocated["materialized"])

        def test_resume_page_writes_records_before_advancing_persistent_cursor(self):
            source = self.view("resumable.json", [self.record("one"), self.record("two"), self.record("other", provider="q")])
            state = self.root / "cursor.json"
            first_page, second_page = self.root / "page-one.json", self.root / "page-two.json"
            first = self.call("registry", "catalog", "resume-page", "--catalog", source, "--provider", "p", "--state", state, "--out", first_page, "--limit", 1)
            self.assertTrue(first["pageWritten"])
            self.assertEqual(json.loads(first_page.read_text(encoding="utf-8"))["format"], "cx-catalog-resume-page/1")
            self.assertEqual(json.loads(state.read_text(encoding="utf-8"))["cursor"]["providers"]["p"]["page"], 1)
            second = self.call("registry", "catalog", "resume-page", "--catalog", source, "--provider", "p", "--state", state, "--out", second_page, "--limit", 1)
            self.assertTrue(second["complete"])
            ids = [json.loads(file.read_text(encoding="utf-8"))["records"][0]["id"] for file in (first_page, second_page)]
            self.assertEqual(set(ids), {"one", "two"})
            self.call("registry", "catalog", "resume-page", "--catalog", source, "--provider", "p", "--state", state, "--out", self.root / "wrong.json", "--limit", 2, success=False)

        def test_persistent_snapshot_delta_preserves_partial_absence(self):
            def observed(name, records, snapshot, complete):
                file = self.view(name, records, snapshot)
                value = json.loads(file.read_text(encoding="utf-8"))
                value["coverage"] = {"provider": "p", "registry": "r", "scope": "entire-registry", "complete": complete}
                file.write_text(json.dumps(value), encoding="utf-8")
                return file
            state = self.root / "snapshots.json"
            first = observed("first.json", [self.record("one"), self.record("two")], "one", True)
            common = ["--provider", "p", "--registry", "r", "--scope", "entire-registry", "--state", state]
            result = self.call("registry", "catalog", "snapshot-delta", "--catalog", first, *common, "--out", self.root / "delta-one.json")
            self.assertEqual(len(result["added"]), 2)
            partial = observed("partial.json", [self.record("one")], "partial", False)
            result = self.call("registry", "catalog", "snapshot-delta", "--catalog", partial, *common, "--out", self.root / "delta-partial.json")
            self.assertEqual(result["withdrawn"], [])
            self.assertEqual(result["retainedUnobservedIds"], ["two"])
            final = observed("final.json", [self.record("one")], "final", True)
            result = self.call("registry", "catalog", "snapshot-delta", "--catalog", final, *common, "--out", self.root / "delta-final.json")
            self.assertEqual(result["withdrawn"], ["two"])
            self.assertFalse(result["consumptionAllowed"])

        def test_pkg_config_import_writes_a_real_cps_descriptor(self):
            source = self.root / "Local.pc"
            source.write_text("Name: Local package\nVersion: 1.5\nCflags: -DLOCAL=1\nLibs: -llocal\nLibs.private: -lprivate\n", encoding="utf-8")
            descriptor = self.root / "Local.cps"
            imported = self.call("interop", "cps", "pkg-config-import", "--from", source, "--out", descriptor, "--json")
            self.assertEqual(imported["descriptor"], json.loads(descriptor.read_text(encoding="utf-8")))
            self.assertFalse(imported["metadata"]["materialized"])
            self.assertEqual(imported["metadata"]["staticComponent"], "main-static")
            resolved = self.call("interop", "cps", "resolve", "--from", descriptor, "--component", "main-static", "--backend", "gnu")
            self.assertIn("-llocal", resolved["usage"]["link_flags"])
            self.assertIn("-lprivate", resolved["usage"]["link_flags"])
            self.assertIn("LOCAL=1", resolved["usage"]["definitions"])
            source.write_text("Name: Local\nVersion: 1\nRequires.private: absent\n", encoding="utf-8")
            self.call("interop", "cps", "pkg-config-import", "--from", source, success=False)

    suite = unittest.defaultTestLoader.loadTestsFromTestCase(CatalogCpsTools)
    return 0 if unittest.TextTestRunner(verbosity=2).run(suite).wasSuccessful() else 1


if __name__ == "__main__":
    raise SystemExit(main())
