#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Generate CX-Index P0 read-contract artifacts; no server or database."""
import argparse
from copy import deepcopy
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FORMAT = "cx-catalog-http/1"
SCHEMA_ID = "urn:cx:schema:catalog-http:1"
DIALECT = "https://json-schema.org/draft/2020-12/schema"


def ref(name):
    return {"$ref": "#/$defs/" + name}


def string(maximum=256, minimum=1):
    return {"type": "string", "minLength": minimum, "maxLength": maximum}


def nullable(schema):
    return {"anyOf": [schema, {"type": "null"}]}


def enum(*values):
    return {"enum": list(values)}


def obj(fields, required=None):
    return {"type": "object", "properties": fields,
            "required": list(fields) if required is None else required,
            "additionalProperties": False}


def array(items, maximum):
    return {"type": "array", "items": items, "maxItems": maximum}


def response(kind, extra):
    return obj({"format": {"const": FORMAT}, "kind": {"const": kind},
                "snapshotId": ref("SnapshotId"), "coverage": ref("Coverage"),
                "warnings": array(ref("Warning"), 100), **extra})


def page(kind, item):
    return response(kind, {"items": array(ref(item), 100), "pagination": ref("Pagination")})


DEFS = {
    # Existing publication IDs are case-sensitive opaque strings; UTF-8 byte
    # bounds and canonical path decoding are runtime responsibilities.
    "SnapshotId": string(64),
    "PublicId": string(512),
    "Cursor": {**string(2048), "description":
               "Opaque cursor bound to effective snapshot, canonical query/filters, order and last key. Not a package ID."},
    "Limit": {"type": "integer", "minimum": 1, "maximum": 100, "default": 25},
    "CoverageState": enum("complete", "partial", "blocked", "sample", "failed", "unknown"),
    "Warning": obj({"code": string(64), "message": string(1024)}),
    "Coordinate": obj({"provider": string(64), "registry": string(64), "name": string()}),
    "ReleaseCoordinate": obj({"provider": string(64), "registry": string(64), "name": string(),
                               "version": string(256, 0),
                               "versionScheme": nullable(string(64)),
                               # Preserve raw provider revision JSON and exact variant object,
                               # including distinguishing unknown/empty values.
                               "revision": {}, "variant": {"type": "object"}}),
    "Capability": obj({"kind": enum("native-source", "source", "binary", "headers",
                                   "auto-payload", "payload", "metadata-only", "unknown"),
                       "metadataOnly": nullable({"type": "boolean"}),
                       "consumptionAllowed": nullable({"type": "boolean"})}),
    "Availability": enum("observed", "withdrawn", "removed", "not-observed", "unknown"),
    "SourceCoverage": obj({"sourceId": ref("PublicId"), "provider": string(64), "registry": string(64),
                           "current": ref("CoverageState"), "history": ref("CoverageState"),
                           "target": ref("CoverageState"),
                           "requestedScope": nullable(string(1024)), "actualScope": nullable(string(1024)),
                           "observedRecordCount": nullable({"type": "integer", "minimum": 0})}),
    "Coverage": obj({"scopeBasis": {"const": "declared-sources-only"}, "status": ref("CoverageState"),
                     "sources": array(ref("SourceCoverage"), 256)}),
    "Provenance": obj({"sourceId": ref("PublicId"), "checkpoint": nullable(string(1024)),
                       "publicLocator": nullable(string(2048))}),
    "PackageSummary": obj({"packageId": ref("PublicId"), "coordinate": ref("Coordinate"),
                           "description": nullable(string(2048, 0)), "coverage": ref("CoverageState")}),
    "Release": obj({"releaseId": ref("PublicId"), "packageId": ref("PublicId"),
                    "coordinate": ref("ReleaseCoordinate"), "capability": ref("Capability"),
                    "availability": ref("Availability"), "yanked": nullable({"type":"boolean"}),
                    "provenance": array(ref("Provenance"), 100)}),
    "Source": obj({"coverage": ref("SourceCoverage"), "provenance": ref("Provenance")}),
    "Snapshot": obj({"snapshotId": ref("SnapshotId"), "coverage": ref("Coverage"),
                     "publishedAt": nullable({"type":"string", "format":"date-time"})}),
    "Pagination": obj({"limit": ref("Limit"), "nextCursor": nullable(ref("Cursor"))}),
    "Problem": obj({"type": {"type":"string","format":"uri-reference"}, "title": string(256),
                    "status": enum(400,404,409,410,422,429,503), "code": string(64),
                    "detail": string(1024), "instance": nullable(string(2048)),
                    "snapshotId": nullable(ref("SnapshotId")), "coverage": nullable(ref("Coverage")),
                    "fieldPath": nullable(string(256))},
                   required=["type","title","status","code","detail"]),
}

# A metadata-only row is not consumable, including unknown not interpreted as
# approval. This schema protects the wire representation, not material policy.
DEFS["Capability"]["allOf"] = [
    {"if": {"properties":{"kind":{"const":"metadata-only"}}},
     "then": {"properties":{"metadataOnly":{"const":True},"consumptionAllowed":{"const":False}}}},
    {"if": {"properties":{"metadataOnly":{"const":True}}},
     "then": {"properties":{"consumptionAllowed":{"const":False}}}},
    {"if": {"properties":{"consumptionAllowed":{"const":True}}},
     "then": {"properties":{"metadataOnly":{"const":False},
                           "kind":{"not":{"enum":["metadata-only","unknown"]}}}}}
]

# Each list query has explicit cursor dependency. This is an object-level
# contract: HTTP individual Parameter Objects alone cannot encode dependency.
DEFS["PageQuery"] = obj({"snapshot": ref("SnapshotId"),"cursor":ref("Cursor"),"limit":ref("Limit")},
                        required=[])
DEFS["PageQuery"]["dependentRequired"] = {"cursor":["snapshot"]}
DEFS["PackageQuery"] = obj({
    **DEFS["PageQuery"]["properties"], "query": string(512, 0), "provider":string(64),
    "registry":string(64), "name":string(), "target":string(256),
    "capability": deepcopy(DEFS["Capability"]["properties"]["kind"]),
    "sort": {**enum("relevance","name","provider"),"default":"relevance"}
}, required=[])
DEFS["PackageQuery"]["dependentRequired"] = {"cursor":["snapshot"]}
DEFS["CurrentSnapshot"] = response("current-snapshot", {"item":ref("Snapshot")})
DEFS["SnapshotPage"] = page("snapshot-page", "Snapshot")
# P1: observed publication change-event page only, not inferred set difference.
DEFS["SnapshotDiffQuery"] = obj({"from":ref("SnapshotId"),"cursor":ref("Cursor"),"limit":ref("Limit")},required=["from"])
DEFS["DiffMembership"] = obj({"availability":enum("observed","withdrawn","removed","not-observed","yanked","unknown"),
    "capability":enum("metadata-only","source","binary","unknown"),
    "version":nullable(string(256,0)),"revision":{},"variant":nullable({"type":"object"})})
DEFS["SnapshotChange"] = obj({"recordId":ref("PublicId"),"sourceId":ref("PublicId"),"packageId":ref("PublicId"),
    "eventKind":enum("add","update","remove","yank","withdraw","restore"),
    "evidenceKind":enum("explicit-upstream","complete-comparable-scope","observation"),
    "evidenceDimension":enum("current","history","target"),"checkpoint":string(1024),
    "reason":string(1024),"before":nullable(ref("DiffMembership")),"after":nullable(ref("DiffMembership"))})
DEFS["SnapshotDiff"] = response("snapshot-diff",{"fromSnapshotId":ref("SnapshotId"),
    "items":array(ref("SnapshotChange"),100),"pagination":ref("Pagination")})
DEFS["SourcePage"] = page("source-page", "Source")
DEFS["SourceDetail"] = response("source-detail", {"item":ref("Source")})
DEFS["PackagePage"] = page("package-page", "PackageSummary")
DEFS["PackageDetail"] = response("package-detail", {"item":ref("PackageSummary")})
DEFS["ReleasePage"] = page("release-page", "Release")
DEFS["ReleaseDetail"] = response("release-detail", {"item":ref("Release")})

# Metadata-only local publication layout and exact direct observation
# projections. This does not synthesize a native upstream manifest.
DEFS["ShardEntry"] = obj({"path": string(1024), "compression": enum("none","gzip"),
                          "recordCount": {"type":"integer","minimum":0},
                          "uncompressedBytes": {"type":"integer","minimum":0},
                          "compressedBytes": {"type":"integer","minimum":0},
                          "provider": string(64), "recordIds": array(ref("PublicId"),4096),
                          "recordIdsComplete":{"type":"boolean"}},
                         required=["path","compression","recordCount","uncompressedBytes","provider"])
DEFS["ShardEntry"]["additionalProperties"]=True  # Existing opaque manifest extensions remain intact.
DEFS["ShardEntry"]["allOf"]=[
    {"if":{"properties":{"compression":{"const":"gzip"}}},"then":{"required":["compressedBytes"]}}
]
DEFS["ObservationManifest"] = obj({"format":{"const":"cx-catalog-observation-shards/1"},
                                    "snapshotId":ref("SnapshotId"),"metadataOnly":{"const":True},
                                    "consumptionAllowed":{"const":False},"compression":enum("none","gzip"),
                                    "coverage":{"type":"object"},"sources":{"type":"array","items":{"type":"object"}},
                                    "shards":array(ref("ShardEntry"),500000)})
DEFS["ObservationManifest"]["additionalProperties"]=True
DEFS["ShardReference"] = obj({"shardId":ref("PublicId"), "path":string(1024)})
DEFS["ManifestDetail"] = response("manifest-detail", {
    "manifest":ref("ObservationManifest"),"shards":array(ref("ShardReference"),500000)})
# Equality of manifest snapshot and envelope, and exact bijection between
# references and actual published entries, are server/database invariants.
DEFS["DependencyObservation"] = obj({
    "ownerReleaseId":ref("PublicId"),"recordId":ref("PublicId"),"name":string(),
    "provider":nullable(string(64)),"registry":nullable(string(64)),
    "role":nullable(string(64,0)), "versionExpression":nullable(string(1024,0)),
    "condition": {}, "unresolved": nullable({"type":"boolean"}),
    "raw":{"type":["object","string"]}, "consumptionAllowed":{"const":False}
})
DEFS["DependencyPage"] = page("dependency-page","DependencyObservation")
DEFS["DependentPage"] = page("dependent-page","DependencyObservation")
DEFS["DependencyQuery"] = obj({**DEFS["PageQuery"]["properties"],"role":string(64)},required=[])
DEFS["DependencyQuery"]["dependentRequired"]={"cursor":["snapshot"]}
# Preserve native catalog facet state and raw typed value; no grouping
# missing/null/empty into one display string.
DEFS["FacetValue"] = {"oneOf":[
    obj({"state":{"const":"missing"}}),obj({"state":{"const":"null"}}),
    obj({"state":{"const":"empty"},"value":{"const":""}}),
    obj({"state":{"const":"known"},"value":{"not":{"enum":[None,""]}}})
]}
DEFS["FacetGroup"] = obj({
    "identity":obj({name:ref("FacetValue") for name in ("provider","registry","name","platform","variant")}),
    "recordCount":{"type":"integer","minimum":0},"versionCount":{"type":"integer","minimum":0},
    "unknownVersionRecords":{"type":"integer","minimum":0},
    "classifications":array(obj({"availability":ref("FacetValue"),"material":ref("FacetValue"),
                                  "recordCount":{"type":"integer","minimum":0}}),1000)
})
DEFS["FacetQuery"] = obj({name:deepcopy(schema) for name,schema in DEFS["PackageQuery"]["properties"].items()
                          if name not in ("cursor","sort")},required=[])
DEFS["FacetResult"] = response("facet-result",{
    "items":array(ref("FacetGroup"),100),"limit":ref("Limit"),
    "matchedRecordCount":nullable({"type":"integer","minimum":0}),
    "totalGroups":nullable({"type":"integer","minimum":0}),"truncated":{"type":"boolean"}})
DEFS["SuggestionQuery"] = obj({"snapshot":ref("SnapshotId"),"limit":ref("Limit"),
                                "query":string(512,0),"provider":string(64),"registry":string(64)},required=[])
DEFS["Suggestion"] = obj({"packageId":ref("PublicId"),"nativeId":ref("PublicId"),
                          "coordinate":ref("Coordinate"),"label":string(1024)})
DEFS["SuggestionResult"] = response("suggestion-result",{
    "items":array(ref("Suggestion"),100),"limit":ref("Limit")})
# Coherent read contract slices, not every future P0 endpoint.
# path, operation, response schema, query model (None = only optional snapshot
# except current), optional typed path ID.
ROUTES = [
    ("/snapshots/current","getCurrentSnapshot","CurrentSnapshot",None,None),
    ("/snapshots","listSnapshots","SnapshotPage","PageQuery",None),
    ("/snapshots/{snapshotId}/diff","getSnapshotDiff","SnapshotDiff","SnapshotDiffQuery","snapshotId"),
    ("/sources","listSources","SourcePage","PageQuery",None),
    ("/sources/{sourceId}","getSource","SourceDetail",None,"sourceId"),
    ("/packages","searchPackages","PackagePage","PackageQuery",None),
    ("/packages/{packageId}","getPackage","PackageDetail",None,"packageId"),
    ("/packages/{packageId}/versions","listVersions","ReleasePage","PageQuery","packageId"),
    ("/releases/{releaseId}","getRelease","ReleaseDetail",None,"releaseId"),
    ("/snapshots/{snapshotId}/manifest","getSnapshotManifest","ManifestDetail",None,"snapshotId"),
    ("/releases/{releaseId}/dependencies","listDependencies","DependencyPage","DependencyQuery","releaseId"),
    ("/packages/{packageId}/dependents","listDependents","DependentPage","DependencyQuery","packageId"),
    ("/facets","getFacets","FacetResult","FacetQuery",None),
    ("/suggestions","getSuggestions","SuggestionResult","SuggestionQuery",None)
]
SHARD_ROUTE = "/snapshots/{snapshotId}/shards/{shardId}"
ERRORS = {
    400:"Invalid query, cursor syntax or parameter",
    404:"Exact resource absent in known scope; unknown coverage is not absence",
    409:"Cursor or snapshot binding conflict",
    410:"Requested retained identity no longer available; never substitute current",
    422:"Unsupported filter or version semantics",
    429:"Request budget exceeded",
    503:"Selected published data temporarily unavailable"
}
PIN = ("If snapshot is omitted on first request, bind the current published snapshot once. "
       "Return its concrete ID. Subsequent queries/cursors must use that ID. "
       "A cursor is bound to canonical filters/order/last key; mismatches return 409.")
STABLE_ORDER = ("Deterministic order with stable source-qualified ID tie-break. "
                "No cross-provider version ordering or same-name merging.")


def openapi_refs(value):
    if isinstance(value, dict):
        return {k: (v.replace("#/$defs/","#/components/schemas/",1)
                    if k == "$ref" and v.startswith("#/$defs/") else openapi_refs(v))
                for k,v in value.items()}
    if isinstance(value, list):
        return [openapi_refs(v) for v in value]
    return value


def schema_document():
    responses = [ref(r[2]) for r in ROUTES] + [ref("Problem")]
    return {"$schema":DIALECT,"$id":SCHEMA_ID,"title":"CX-Index P0 HTTP wire contract",
            "description":"Schema data only; no HTTP server or snapshot publication.",
            "oneOf":responses,"$defs":deepcopy(DEFS)}


def openapi_document():
    paths = {}
    for path,op,result,query,path_id in ROUTES:
        parameters = []
        if path_id:
            parameters.append({"name":path_id,"in":"path","required":True,
                               "schema":ref("SnapshotId" if path_id=="snapshotId" else "PublicId"),
                               "description":"Opaque source-qualified identity, not a database row number."})
        if query:
            for name,schema in DEFS[query]["properties"].items():
                parameter={"name":name,"in":"query","required":name in DEFS[query]["required"],"schema":schema}
                if name=="cursor":
                    parameter["description"]=("Bound to exact path snapshot and from predecessor." if query=="SnapshotDiffQuery" else "Requires explicit snapshot; see pinned-query contract.")
                parameters.append(parameter)
        elif path!="/snapshots/current" and path_id!="snapshotId":
            parameters.append({"name":"snapshot","in":"query","required":False,"schema":ref("SnapshotId")})
        parameters.append({"name":"If-None-Match","in":"header","required":False,
                           "schema":string(1024),"description":"Conditional current or pinned representation."})
        responses = {
            "200":{"description":"Typed response; partial coverage is explicit, never inferred complete",
                   "headers":{"ETag":{"schema":{"type":"string"}},
                              "Cache-Control":{"schema":{"type":"string"}}},
                   "content":{"application/json":{"schema":ref(result)}}},
            "304":{"description":"Unchanged selected representation; no response body",
                   "headers":{"ETag":{"schema":{"type":"string"}}}}
        }
        for status,description in ERRORS.items():
            error_schema={"allOf":[ref("Problem"),{"properties":{"status":{"const":status}}}]}
            responses[str(status)]={"description":description,
                                    "content":{"application/problem+json":{"schema":error_schema}}}
            if status==429:
                responses[str(status)]["headers"]={"Retry-After":{"schema":{"type":"string"}}}
        operation={"operationId":op,"description":("Resolve current published snapshot." if path=="/snapshots/current"
                     else PIN+" "+STABLE_ORDER),"parameters":parameters,"responses":responses}
        if op=="getSnapshotDiff":
            operation["description"]=("P1 direct published predecessor change events only; path snapshot and required from must be same channel lineage and direct parent. "
                "No inferred deletion/withdrawal/restore from incomplete observation, no ABI comparison. "
                "Before/after memberships and original evidence remain explicit; cursor binds both IDs, limit and exact event key.")
        elif path_id=="snapshotId":
            operation["description"] = (
                "Return this exact published metadata-only observation manifest and opaque shard references. "
                "Envelope, manifest snapshot and every reference must agree with actual immutable publication. "
                "No current alias substitution; unapproved formats/material are not rehosted.")
        elif op in ("listDependencies","listDependents"):
            operation["description"] += (" Direct recorded observations only; role, unresolved and raw condition preserved. "
                                          "This is not a resolved, recursive or consumable dependency graph.")
        elif op in ("getFacets","getSuggestions"):
            operation["description"] += " Bounded current snapshot result; no cursor or unproved exhaustive count."
        if query:
            # Vendor extension references canonical typed query object as
            # OpenAPI parameter objects do not express cursor dependencies.
            operation["x-cx-query-schema"]=ref(query)
        paths[path]={"get":operation}
    # Shard bytes are deliberately outside the JSON wire-model union.
    # Advertise stored compression, not transparently transformed gzip content.
    shard_responses = {
        "200":{"description":"Exact published metadata shard bytes, in manifest-declared storage format",
               "headers":{"ETag":{"schema":{"type":"string"}},
                          "Cache-Control":{"schema":{"type":"string"}}},
               "content":{"application/x-ndjson":{"schema":{"type":"string","format":"binary"}},
                          "application/gzip":{"schema":{"type":"string","format":"binary"}}}},
        "304":{"description":"Unchanged selected shard; no body",
               "headers":{"ETag":{"schema":{"type":"string"}}}}
    }
    for status,description in ERRORS.items():
        shard_responses[str(status)]={"description":description,"content":{"application/problem+json":{
            "schema":{"allOf":[ref("Problem"),{"properties":{"status":{"const":status}}}]}}}}
        if status==429:
            shard_responses[str(status)]["headers"]={"Retry-After":{"schema":{"type":"string"}}}
    paths[SHARD_ROUTE]={"get":{"operationId":"getSnapshotShard",
        "description":"Exact manifest-member lookup by published opaque shard ID; no arbitrary path. "
                      "Snapshot must be explicitly selected, with no fallback to current. Metadata bytes only.",
        "parameters":[{"name":"snapshotId","in":"path","required":True,"schema":ref("SnapshotId")},
                      {"name":"shardId","in":"path","required":True,"schema":ref("PublicId")},
                      {"name":"If-None-Match","in":"header","required":False,"schema":string(1024)}],
        "responses":shard_responses}}
    return openapi_refs({"openapi":"3.1.0","jsonSchemaDialect":DIALECT,
                         "info":{"title":"CX-Index public read API contract","version":"1.0.0",
                                 "description":"P0 discovery contract slice; intended paths, no running service implied."},
                         "servers":[{"url":"/api/v1"}],"security":[],
                         "x-cx-server-persistence":{
                             "engine":"sqlite",
                             "status":"contract-only",
                             "reader":"read-only-connection",
                             "requestSnapshot":"pinned-read-transaction",
                             "publish":"atomic-active-pointer",
                             "offlineProjection":"separate-snapshot-synced-sqlite",
                             "description":"Server storage choice, not a new wire format or claim of live database/API implementation."
                         },
                         "paths":paths,"components":{"schemas":deepcopy(DEFS)}})


def artifacts():
    return {"schema/cx-index-http.schema.json":schema_document(),
            "cx-index/api/openapi.json":openapi_document()}


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--write",action="store_true",help="write schema artifacts")
    args=parser.parse_args()
    for name,expected in artifacts().items():
        destination=ROOT/name
        if args.write:
            destination.parent.mkdir(parents=True,exist_ok=True)
            destination.write_text(json.dumps(expected,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
        elif not destination.is_file() or json.loads(destination.read_bytes())!=expected:
            parser.error(name+" differs; run with --write")


if __name__=="__main__":
    main()
