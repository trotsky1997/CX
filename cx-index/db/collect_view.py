# SPDX-License-Identifier: Apache-2.0
"""Adapt one genuine CX local collector's explicit input scope to canonical ingestion."""
from copy import deepcopy
from urllib.parse import quote


def adapt_collection(report, *, scope, revision, documents, origin, license_url):
    if report.get("format")!="cx-catalog-view/1":
        raise ValueError("expected native collection view")
    manifest=report.get("manifest",{})
    sources=manifest.get("sources",[])
    coverage=report.get("coverage",{})
    records=report.get("records",[])
    if len(sources)!=1 or coverage.get("inputScopeOnly") is not True:
        raise ValueError("expected explicit single-source local input scope")
    source=deepcopy(sources[0])
    if source.get("snapshot",{}).get("identity")!=revision or manifest.get("snapshotId")!=revision:
        raise ValueError("collector checkpoint differs from requested pinned input")
    if source.get("coverage")!=coverage:
        raise ValueError("collector source coverage differs from report")
    if not isinstance(scope,str) or not scope or not documents or not isinstance(records,list):
        raise ValueError("explicit document scope required")
    if not all(isinstance(k,str) and isinstance(v,str) and v.startswith("https://") for k,v in documents.items()):
        raise ValueError("explicit public document locations required")
    provider,registry=source.get("provider"),source.get("registry")
    if not isinstance(provider,str) or not isinstance(registry,str) or not source.get("id"):
        raise ValueError("source coordinate missing")
    sid=source["id"]+":scope:"+quote(scope,safe="")
    # No registry-wide completeness assertion. Keep collector's explicit
    # completeForInput separately from canonical partial coverage.
    source["coverage"]={**deepcopy(coverage),"collectorSourceId":source["id"],
      "scope":scope,"status":"partial","complete":False,"publicMetadataDocuments":dict(documents),
      "sourceOrigin":origin,"sourceLicense":license_url,"upstreamRevision":revision}
    source["id"]=sid
    source["snapshot"]={**source["snapshot"],"id":revision}
    output=[]
    for record in records:
        row=deepcopy(record);i=row.get("identity",{});obs=row.get("observed",{})
        if i.get("provider")!=provider or i.get("registry")!=registry or obs.get("sourcePath") not in documents:
            raise ValueError("collector record not attributable to explicit source scope")
        if obs.get("snapshot")!=revision or row.get("capability")!="metadata-only" or obs.get("resolverAuthorized") is not False:
            raise ValueError("invalid collector observation provenance/authority")
        if row.get("sourceIds") not in (None,[source["coverage"]["collectorSourceId"]]):
            raise ValueError("unexpected source ownership")
        row["sourceIds"]=[sid]
        output.append(row)
    return {"format":"cx-catalog-view/1","manifest":{"snapshotId":revision,"sources":[source]},
      "coverage":{"status":"partial","complete":False,"sourceInputScopeOnly":True},
      "records":output,"issues":deepcopy(report.get("issues",[])),"consumptionAllowed":False}


def merge_scopes(views, *, snapshot):
    result={"format":"cx-catalog-view/1","manifest":{"snapshotId":snapshot,"sources":[]},
      "coverage":{"status":"partial","complete":False,"sourceInputScopeOnly":True},
      "records":[],"issues":[],"consumptionAllowed":False}
    for view in views:
        result["manifest"]["sources"].extend(view["manifest"]["sources"])
        result["records"].extend(view["records"])
        result["issues"].extend(view.get("issues",[]))
    return result
