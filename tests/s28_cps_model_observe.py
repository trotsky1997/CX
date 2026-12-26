#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual local CPS model and role-separated closure observations only."""
import json
from pathlib import Path

from s01_native_first_dogfood_cli import absolute,exec_receipts,FORBIDDEN
from s16_native_sdk_trace import completed_calls,OPEN

WORK=("descriptorFiles","descriptorBytes","jsonNodes","maxJsonDepth","directoryEntries","components",
      "configurations","requirements","ignoredComponents","componentSelections","componentSelectionReuses",
      "platformChecks","platformReuses","referenceVisits","dependencyEdges")


def model_work(work):
    assert all(type(work.get(key)) is int and work[key]>=0 for key in WORK),work
    return work


def model_trace(raw,cx,root):
    rows=exec_receipts(raw)
    assert len(rows)==1 and absolute(rows[0]["exe"],root)==cx,rows
    assert not FORBIDDEN.search(Path(rows[0]["exe"]).name)
    assert not any("connect(" in line and ("AF_INET" in line or "AF_INET6" in line) for line in raw.splitlines()),raw
    # Only descriptors/model reports may be interpreted here; an artifact
    # path mentioned by the model is not a physical material operation.
    opened=[]
    for _,line in completed_calls(raw):
        match=OPEN.match(line)
        if match and match.group(3):
            p=Path(match.group(3))
            if p.is_absolute() and p.is_relative_to(root):
                assert p.suffix not in (".a",".so",".obj",".o",".dll",".lib",".bmi",".h",".hpp"),p
                opened.append(str(p))
    return opened


def json_extent(value,depth=0):
    children=value.values() if isinstance(value,dict) else value if isinstance(value,list) else None
    if children is None:return 1,0
    extents=[json_extent(child,depth+1) for child in children]
    return 1+sum(n for n,d in extents),max([depth+1]+[d for n,d in extents])


def inspect_observation(report,descriptor,ignored=0):
    raw=json.loads(descriptor.read_text())
    assert report["format"]=="cx.cps.package/1" and report["modelScope"]=="native-cps-model-v1"
    assert report["metadataOnly"] is True and report["materialized"] is False and report["consumptionAllowed"] is False
    assert report["source"]["descriptor"]==str(descriptor)
    assert report["prefix"]==str(descriptor.parents[3])
    assert report["name"]==raw["name"] and report["cps_version"]=="0.15"
    assert report["version"]==raw["version"] and report["compat_version"]==raw.get("compat_version","")
    assert report["raw"]==raw
    assert report["requirements"]==raw.get("requires",{}) and report["platform"]==raw.get("platform",{})
    assert report["default_components"]==raw.get("default_components",[]) and report["configurations"]==raw.get("configurations",[])
    work=model_work(report["work"])
    assert work["descriptorFiles"]==1 and work["descriptorBytes"]==descriptor.stat().st_size
    assert work["components"]==len(raw["components"]) and work["ignoredComponents"]==ignored
    assert work["requirements"]==len(raw.get("requires",{}))
    assert (work["jsonNodes"],work["maxJsonDepth"])==json_extent(raw)
    assert work["configurations"]==sum(len(c.get("configurations",{})) for c in raw["components"].values())
    assert len(report["components"])==len(raw["components"])-ignored
    return work


def widget_resolution(report,widget,atlas,configuration):
    assert report["format"]=="cx-cps-resolution/1" and report["modelScope"]=="native-cps-model-v1"
    assert report["metadataOnly"] is True and report["materialized"] is False and report["consumptionAllowed"] is False
    assert "native" not in report
    rows=report["selected"]
    selected={row["name"]:row for row in rows}
    assert len(rows)==len(selected)==4
    assert set(selected)=={"Widget:client","Widget:engine","Widget:linkkit","Atlas:headers"}
    assert rows[0]["name"]=="Widget:client"
    order=[row["name"] for row in rows]
    assert order.index("Widget:engine")<order.index("Atlas:headers")
    for name,row in selected.items():
        assert row["configuration"]==configuration and row["descriptor"]==str(atlas if name.startswith("Atlas") else widget)
        assert row["version"]==("1.4.0" if "atlas-x64" in str(atlas) else "1.5.0") if name.startswith("Atlas") else row["version"]=="2.3.1"
        assert row["link"] is True and row["runtime"] is True
        assert row["compile"] is (name!="Widget:linkkit")
    usage=report["usage"]
    assert usage["format"]=="cx.cps.usage/1"
    widget_prefix=widget.parents[3];atlas_prefix=atlas.parents[3]
    arch="x64" if "atlas-x64" in str(atlas) else "arm"
    assert set(usage["includes"])=={str(widget_prefix/"include/client"),str(atlas_prefix/("include/atlas-"+arch))}
    assert len(usage["includes"])==2
    assert set(usage["definitions"])=={"WIDGET_CLIENT=1","WIDGET_"+configuration.upper()+"=1",
                                      "ATLAS_"+configuration.upper()+"="+arch.upper()+"_ID"}
    assert len(usage["definitions"])==3
    assert usage["compile_features"]==["cxx_std_23"]
    artifact="libwidget-debug.a" if configuration=="Debug" else "libwidget.a"
    assert usage["link_libraries"]==[str(widget_prefix/"lib"/artifact),str(widget_prefix/"lib/libwidget-link.a")]
    work=model_work(report["work"])
    assert work["dependencyEdges"]==4 and work["referenceVisits"]>=5
    assert work["componentSelections"]>=4 and work["componentSelectionReuses"]>=1
    assert work["platformChecks"]>=2 and work["platformReuses"]>=1
    return work
