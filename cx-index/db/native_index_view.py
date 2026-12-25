# SPDX-License-Identifier: Apache-2.0
"""Canonical adapter for genuine native cx-index/1 metadata views."""
from copy import deepcopy
from urllib.parse import quote

def adapt_native_index(report, *, token, scope):
    manifest=report.get("manifest",{})
    coverage=report.get("coverage",{})
    records=report.get("records",[])
    registry=manifest.get("registry")
    if (report.get("format")!="cx-catalog-view/1" or manifest.get("format")!="cx-index/1"
        or manifest.get("provider")!="cx" or not isinstance(registry,str) or not registry
        or coverage.get("provider")!="cx" or coverage.get("registry")!=registry
        or coverage.get("sourceFormat")!="cx-index/1" or manifest.get("metadataOnly") is not True
        or manifest.get("resolverAuthorized") is not False or coverage.get("resolverAuthorized") is not False
        or not isinstance(token,str) or not token or not isinstance(scope,str) or not scope
        or not isinstance(records,list)):
        raise ValueError("expected exact native metadata-only index view and explicit snapshot/scope")
    source_id="cx:index:"+quote(registry,safe="")+":scope:"+quote(scope,safe="")
    output=[]
    for record in records:
        row=deepcopy(record)
        identity=row.get("identity",{})
        observed=row.get("observed",{})
        native_id=identity.get("nativeId")
        if (identity.get("provider")!="cx" or identity.get("registry")!=registry
            or not isinstance(native_id,str) or not native_id or row.get("id")!=native_id
            or observed.get("nativeId")!=native_id or observed.get("sourceFormat")!="cx-index/1"
            or observed.get("metadataOnly") is not True or observed.get("resolverAuthorized") is not False
            or observed.get("indexPath")!=manifest.get("indexFile")
            or row.get("capability","metadata-only")!="metadata-only"):
            raise ValueError("native record ownership or metadata-only evidence mismatch")
        row["id"]="cx:index:"+quote(registry,safe="")+":"+quote(native_id,safe="")
        row["capability"]="metadata-only"
        row["sourceIds"]=[source_id]
        observed["indexRecordId"]=native_id
        observed["snapshot"]=token
        output.append(row)
    # No claimed full registry comparison or hash verification. Native
    # source snapshot is explicit local evidence supplied by the caller.
    source_coverage={**deepcopy(coverage),"scope":scope,"status":"partial","complete":False,
                    "sourceFormat":"cx-index/1","nativeIndexFile":manifest.get("indexFile")}
    return {"format":"cx-catalog-view/1","manifest":{"snapshotId":token,"sources":[
        {"id":source_id,"provider":"cx","registry":registry,"snapshot":{"id":token},"coverage":source_coverage}]},
        "coverage":{"status":"partial","complete":False},"records":output,"consumptionAllowed":False}
