#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""P0 schema source test only; actual HTTP/database acceptance is separate."""
from copy import deepcopy
import json
from pathlib import Path
import runpy
import unittest

from jsonschema import Draft202012Validator, FormatChecker

ROOT=Path(__file__).resolve().parents[1]
GEN=runpy.run_path(str(ROOT/"tools/cx_index_http_contract.py"))
SCHEMA=json.loads((ROOT/"schema/cx-index-http.schema.json").read_bytes())
OPENAPI=json.loads((ROOT/"cx-index/api/openapi.json").read_bytes())


def model(name):
    return Draft202012Validator({"$schema":SCHEMA["$schema"],"$defs":SCHEMA["$defs"],
                                 "$ref":"#/$defs/"+name}, format_checker=FormatChecker())


def source(provider="vcpkg"):
    return {"sourceId":"src-"+provider,"provider":provider,"registry":provider,
            "current":"complete","history":"partial","target":"unknown",
            "requestedScope":"current-and-history","actualScope":"current",
            "observedRecordCount":None}


def coverage():
    return {"scopeBasis":"declared-sources-only","status":"partial","sources":[source(),source("bcr")]}


def coordinate(provider="vcpkg"):
    return {"provider":provider,"registry":provider,"name":"fmt"}


def release():
    return {"releaseId":"opaque-release-A","packageId":"opaque-package-A",
            "coordinate":{**coordinate(),"version":"12.2.1","versionScheme":"semver",
                          "revision":2,"variant":{"target":"linux-x64","feature":["core"]}},
            "capability":{"kind":"metadata-only","metadataOnly":True,"consumptionAllowed":False},
            "availability":"observed","yanked":None,
            "provenance":[{"sourceId":"src-vcpkg","checkpoint":"fixed-observation-A","publicLocator":None}]}


def envelope(kind,item):
    return {"format":"cx-catalog-http/1","kind":kind,"snapshotId":"fixture-A",
            "coverage":coverage(),"warnings":[], "item":item}


class ContractTests(unittest.TestCase):
    def test_artifacts_and_actual_schema_refs(self):
        Draft202012Validator.check_schema(SCHEMA)
        self.assertEqual(GEN["schema_document"](),SCHEMA)
        self.assertEqual(GEN["openapi_document"](),OPENAPI)
        self.assertEqual(OPENAPI["openapi"],"3.1.0")
        self.assertEqual(OPENAPI["servers"],[{"url":"/api/v1"}])
        self.assertEqual(OPENAPI["security"],[])
        paths=OPENAPI["paths"]
        self.assertEqual(set(paths),{"/snapshots/current","/snapshots","/sources",
                         "/sources/{sourceId}","/packages","/packages/{packageId}",
                         "/packages/{packageId}/versions","/releases/{releaseId}",
                         "/snapshots/{snapshotId}/manifest","/snapshots/{snapshotId}/shards/{shardId}","/snapshots/{snapshotId}/diff",
                         "/releases/{releaseId}/dependencies","/packages/{packageId}/dependents",
                         "/facets","/suggestions"})
        refs=set(OPENAPI["components"]["schemas"])
        def visit(node):
            if isinstance(node,dict):
                if "$ref" in node:
                    self.assertTrue(node["$ref"].startswith("#/components/schemas/"))
                    self.assertIn(node["$ref"].split("/")[-1],refs)
                for value in node.values():
                    visit(value)
            elif isinstance(node,list):
                for value in node:
                    visit(value)
        visit(OPENAPI)
        for path,entry in paths.items():
            self.assertEqual(set(entry),{"get"})
            op=entry["get"]
            self.assertEqual(set(op["responses"]),
                             {"200","304","400","404","409","410","422","429","503"})
            self.assertNotIn("content",op["responses"]["304"])
            self.assertIn("ETag",op["responses"]["200"]["headers"])
            self.assertIn("Retry-After",op["responses"]["429"]["headers"])
            for status in ("400","404","409","410","422","429","503"):
                error=op["responses"][status]["content"]["application/problem+json"]["schema"]
                self.assertEqual(error["allOf"][1]["properties"]["status"]["const"],int(status))
            for parameter in op["parameters"]:
                if parameter["in"]=="path":
                    self.assertTrue(parameter["required"])
                    self.assertIn("{"+parameter["name"]+"}",path)

    def test_sqlite_persistence_contract_metadata(self):
        persistence=OPENAPI["x-cx-server-persistence"]
        self.assertEqual(persistence["engine"],"sqlite")
        self.assertEqual(persistence["status"],"contract-only")
        self.assertEqual(persistence["reader"],"read-only-connection")
        self.assertEqual(persistence["requestSnapshot"],"pinned-read-transaction")
        self.assertEqual(persistence["publish"],"atomic-active-pointer")
        self.assertEqual(persistence["offlineProjection"],"separate-snapshot-synced-sqlite")

    def test_query_model_and_pin(self):
        v=model("PackageQuery")
        self.assertTrue(v.is_valid({"query":"fmt","provider":"vcpkg","limit":25}))
        self.assertTrue(v.is_valid({"snapshot":"fixture-A","cursor":"opaque","limit":100,"sort":"name"}))
        for bad in ({"cursor":"opaque"}, {"limit":0},{"limit":101},{"limit":True},{"limit":1.5},
                    {"snapshot":""},{"query":"x"*513},{"sort":"global-semver"},{"provider":""},
                    {"fetchUrl":"https://example.invalid/file"}, {"unknownFilter":1}):
            self.assertFalse(v.is_valid(bad),bad)
        self.assertFalse(model("PageQuery").is_valid({"cursor":"opaque"}))
        self.assertEqual(OPENAPI["paths"]["/packages"]["get"]["x-cx-query-schema"],
                         {"$ref":"#/components/schemas/PackageQuery"})
        self.assertIn("mismatches return 409",OPENAPI["paths"]["/packages"]["get"]["description"])

    def test_snapshot_diff_direct_predecessor_contract(self):
        op=OPENAPI["paths"]["/snapshots/{snapshotId}/diff"]["get"]
        self.assertTrue(next(p for p in op["parameters"] if p["name"]=="from")["required"])
        self.assertIn("direct parent",op["description"])
        query=model("SnapshotDiffQuery")
        self.assertTrue(query.is_valid({"from":"S1","limit":25}))
        self.assertFalse(query.is_valid({"cursor":"opaque"}))
        after={"availability":"observed","capability":"metadata-only","version":"1.0","revision":"r1","variant":{"abi":"observed-abi"}}
        item={"recordId":"C-r2","sourceId":"scope-v1:fixture","packageId":"native-package",
            "eventKind":"add","evidenceKind":"observation","evidenceDimension":"current","checkpoint":"r2",
            "reason":"explicit observed record","before":None,"after":after}
        wire=envelope("snapshot-diff",None);wire.pop("item")
        wire.update(fromSnapshotId="S1",items=[item],pagination={"limit":1,"nextCursor":None})
        self.assertTrue(model("SnapshotDiff").is_valid(wire))
        bad=deepcopy(wire);bad["items"][0]["eventKind"]="inferred-delete"
        self.assertFalse(model("SnapshotDiff").is_valid(bad))
        bad=deepcopy(wire);bad["items"][0]["after"]["abiCompatible"]=True
        self.assertFalse(model("SnapshotDiff").is_valid(bad))

    def test_exact_identity_distinct_original_rows(self):
        a=release()
        b=deepcopy(a); b["releaseId"]="opaque-release-B"
        b["coordinate"]["revision"]=3
        c=deepcopy(a); c["releaseId"]="opaque-release-C"; c["packageId"]="opaque-package-C"
        c["coordinate"].update(coordinate("bcr")); c["coordinate"]["variant"]={"target":"linux-arm64"}
        response=envelope("release-page",None); response.pop("item")
        response.update(items=[a,b,c],pagination={"limit":25,"nextCursor":None})
        self.assertTrue(Draft202012Validator(SCHEMA).is_valid(response))
        self.assertEqual(len({item["releaseId"] for item in response["items"]}),3)
        for key in ("provider","registry","version","revision","variant","versionScheme"):
            bad=deepcopy(a);bad["coordinate"].pop(key)
            self.assertFalse(model("Release").is_valid(bad),key)
        bad=deepcopy(a);bad["coordinate"]["provider"]=None
        self.assertFalse(model("Release").is_valid(bad))

    def test_local_publication_timestamp_unknown(self):
        record={"snapshotId":"fixture-A","coverage":coverage(),"publishedAt":None}
        self.assertTrue(model("Snapshot").is_valid(record))
        self.assertTrue(model("Snapshot").is_valid({**record,"publishedAt":"2026-12-24T16:00:00Z"}))
        self.assertFalse(model("Snapshot").is_valid({**record,"publishedAt":0}))
        self.assertFalse(model("Snapshot").is_valid({k:v for k,v in record.items() if k!="publishedAt"}))

    def test_metadata_only_and_unknown(self):
        v=model("Release")
        a=release()
        self.assertTrue(v.is_valid(a))
        bad=deepcopy(a);bad["capability"]["consumptionAllowed"]=True
        self.assertFalse(v.is_valid(bad))
        bad=deepcopy(a);bad["capability"]["metadataOnly"]=False
        self.assertFalse(v.is_valid(bad))
        bad=deepcopy(a);bad["capability"]["consumptionAllowed"]=None
        self.assertFalse(v.is_valid(bad))
        unknown=deepcopy(a);unknown["capability"]={"kind":"unknown","metadataOnly":None,"consumptionAllowed":None}
        self.assertTrue(v.is_valid(unknown))
        unknown["capability"]["consumptionAllowed"]=True
        self.assertFalse(v.is_valid(unknown))
        self.assertIsNone(a["yanked"])  # Unknown is not false.

    def test_partial_current_and_errors(self):
        response=envelope("package-page",None);response.pop("item")
        response.update(items=[],pagination={"limit":25,"nextCursor":None})
        validator=Draft202012Validator(SCHEMA)
        self.assertTrue(validator.is_valid(response)) # Explicit incomplete evidence.
        bad=deepcopy(response);bad.pop("coverage")
        self.assertFalse(validator.is_valid(bad))
        bad=deepcopy(response);bad["snapshotId"]=None
        self.assertFalse(validator.is_valid(bad))
        problem={"type":"urn:cx:problem:cursor-conflict","title":"Cursor binding changed",
                 "status":409,"code":"cursor-conflict","detail":"Use the original snapshot and filters.",
                 "snapshotId":"fixture-A"}
        self.assertTrue(validator.is_valid(problem))
        problem["status"]=200
        self.assertFalse(validator.is_valid(problem))

    def test_metadata_manifest_and_exact_shard_contract(self):
        raw={"format":"cx-catalog-observation-shards/1","snapshotId":"fixture-A",
             "metadataOnly":True,"consumptionAllowed":False,"compression":"gzip",
             "coverage":{"status":"combined-local-inputs","inputs":[]},"sources":[],
             "shards":[{"path":"shards/provider-vcpkg/000000.jsonl","compression":"none",
                        "recordCount":1,"uncompressedBytes":100,"provider":"vcpkg"},
                       {"path":"shards/provider-bcr/000000.jsonl.v1.gz","compression":"gzip",
                        "recordCount":2,"uncompressedBytes":200,"compressedBytes":140,"provider":"bcr",
                        "recordIds":[],"recordIdsComplete":False}]}
        wire=envelope("manifest-detail",None);wire.pop("item")
        wire.update(manifest=raw,shards=[{"shardId":"s1","path":raw["shards"][0]["path"]},
                                         {"shardId":"s2","path":raw["shards"][1]["path"]}])
        self.assertTrue(Draft202012Validator(SCHEMA).is_valid(wire))
        for key,value in (("metadataOnly",False),("consumptionAllowed",True),
                          ("format","cx-upstream-catalog/1")):
            bad=deepcopy(wire);bad["manifest"][key]=value
            self.assertFalse(model("ManifestDetail").is_valid(bad),key)
        bad=deepcopy(wire);bad["manifest"]["shards"][1].pop("compressedBytes")
        self.assertFalse(model("ManifestDetail").is_valid(bad))
        bad=deepcopy(wire);bad["manifest"]["shards"][0]["recordCount"]=-1
        self.assertFalse(model("ManifestDetail").is_valid(bad))
        bad=deepcopy(wire);bad["shards"][0].pop("shardId")
        self.assertFalse(model("ManifestDetail").is_valid(bad))
        op=OPENAPI["paths"]["/snapshots/{snapshotId}/shards/{shardId}"]["get"]
        self.assertEqual({p["name"] for p in op["parameters"] if p["in"]=="path"},{"snapshotId","shardId"})
        self.assertNotIn("snapshot",{p["name"] for p in op["parameters"] if p["in"]=="query"})
        self.assertEqual(set(op["responses"]["200"]["content"]),{"application/x-ndjson","application/gzip"})
        self.assertNotIn("content",op["responses"]["304"])
        manifest=OPENAPI["paths"]["/snapshots/{snapshotId}/manifest"]["get"]
        self.assertNotIn("snapshot",{p["name"] for p in manifest["parameters"]})

    def test_direct_dependency_observations_only(self):
        row={"ownerReleaseId":"source-release","recordId":"native-record","name":"fmt",
             "provider":None,"registry":None,"role":"build","versionExpression":"^12",
             "condition":{"feature":"format"},"unresolved":True,
             "raw":{"name":"fmt","role":"build","condition":{"feature":"format"}},
             "consumptionAllowed":False}
        for kind in ("dependency-page","dependent-page"):
            wire=envelope(kind,None);wire.pop("item")
            wire.update(items=[row],pagination={"limit":25,"nextCursor":None})
            self.assertTrue(Draft202012Validator(SCHEMA).is_valid(wire))
        self.assertTrue(model("DependencyObservation").is_valid({**row,"raw":"fmt >=12",
                        "unresolved":None,"condition":None,"role":None}))
        for changes in ({"consumptionAllowed":True},{"raw":42},{"ownerReleaseId":None},
                        {"resolvedReleaseId":"guessed"}):
            self.assertFalse(model("DependencyObservation").is_valid({**row,**changes}))
        self.assertTrue(model("DependencyQuery").is_valid({"role":"build","snapshot":"fixture-A","cursor":"c1"}))
        self.assertFalse(model("DependencyQuery").is_valid({"cursor":"c1"}))
        self.assertFalse(model("DependencyQuery").is_valid({"depth":5}))

    def test_native_facet_value_and_suggestion_identity(self):
        v=model("FacetValue")
        variants=[{"state":"missing"},{"state":"null"},{"state":"empty","value":""},
                  {"state":"known","value":False},{"state":"known","value":0},
                  {"state":"known","value":{"target":"linux"}}]
        for value in variants:
            self.assertTrue(v.is_valid(value),value)
        for bad in ({"state":"missing","value":None},{"state":"known","value":None},
                    {"state":"known","value":""},{"state":"empty","value":"x"},
                    {"state":"null","value":0},{"state":"known"}):
            self.assertFalse(v.is_valid(bad),bad)
        group={"identity":dict(zip(("provider","registry","name","platform","variant"),
                                     [variants[4],variants[3],variants[5],variants[0],variants[1]])),
               "recordCount":3,"versionCount":2,"unknownVersionRecords":1,
               "classifications":[{"availability":variants[0],"material":variants[1],"recordCount":3}]}
        wire=envelope("facet-result",None);wire.pop("item")
        wire.update(items=[group],limit=25,matchedRecordCount=3,totalGroups=None,truncated=True)
        self.assertTrue(Draft202012Validator(SCHEMA).is_valid(wire))
        bad=deepcopy(wire);bad["items"][0]["unknownVersionRecords"]=-1
        self.assertFalse(model("FacetResult").is_valid(bad))
        self.assertFalse(model("FacetQuery").is_valid({"cursor":"opaque","snapshot":"fixture-A"}))
        self.assertFalse(model("SuggestionQuery").is_valid({"query":"f","cursor":"opaque"}))
        same_name=[{"packageId":"opaque-A","nativeId":"native-fmt","coordinate":coordinate("vcpkg"),"label":"fmt/vcpkg"},
                   {"packageId":"opaque-B","nativeId":"native-fmt","coordinate":coordinate("bcr"),"label":"fmt/bcr"}]
        wire=envelope("suggestion-result",None);wire.pop("item")
        wire.update(items=same_name,limit=25)
        self.assertTrue(Draft202012Validator(SCHEMA).is_valid(wire))
        bad=deepcopy(wire);bad["items"][0].pop("nativeId")
        self.assertFalse(model("SuggestionResult").is_valid(bad))


if __name__=="__main__":
    unittest.main()
