#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Read actual installed closure, genuine Native archive and consumer identity."""
import json
from pathlib import Path

from s13_native_linker_observe import archive_members,exact_global
from s11_native_machine_elf import read_tables
from s12_native_abi_elf import inspect_external_pair

DESCRIPTOR=Path("lib/cps/Choice/Choice.cps")
HEADER=Path("include/choice/choose.hpp")
ARCHIVE=Path("lib/libchoice.a")
RECEIPT=Path(".cx-cps-install.json")
EXTRA=Path("private/include/choice/private.hpp")
WORK=("materialFiles","materialBytes","comparedFiles","comparedBytes","copiedFiles","copiedBytes","reusedFiles","publicationCount")


def installed_observation(report,source,prefix,version,status,copied,reused,publications):
    assert report["format"]=="cx-native-cps-install/1" and report["materialScope"]=="native-cps-installed-v1"
    assert report["target"]=="linux-x64" and report["package"]=="Choice" and report["version"]==version
    assert report["prefix"]==str(prefix) and report["descriptor"]==DESCRIPTOR.as_posix()
    assert report["status"]==status and report["materialized"] is True and report["consumptionAllowed"] is True
    assert report["bodySafety"]=="unproved"
    assert {(row["component"],row["configuration"]) for row in report["selected"]}=={("api","Release"),("headers","Release")}
    assert len(report["selected"])==2
    files=report["files"]
    expected={DESCRIPTOR:"descriptor",HEADER:"header",ARCHIVE:"archive"}
    assert len(files)==3 and [row["path"] for row in files]==sorted(row["path"] for row in files)
    assert {Path(row["path"]):row["kind"] for row in files}==expected
    for row in files:
        file=prefix/row["path"]
        assert file.is_file() and not file.is_symlink()
        assert type(row["bytes"]) is int and row["bytes"]==file.stat().st_size
    raw=json.loads((prefix/RECEIPT).read_text())
    assert raw=={k:v for k,v in report.items() if k not in ("prefix","status","work","materialized","consumptionAllowed","bodySafety")}
    declared=json.loads((prefix/DESCRIPTOR).read_text())
    assert declared["name"]=="Choice" and declared["version"]==version and declared["cps_version"]=="0.15"
    assert declared["cps_path"]=="@prefix@/lib/cps/Choice"
    assert set(declared["components"])=={"api","headers"}
    assert not (prefix/EXTRA).exists()
    assert (prefix/HEADER).read_bytes()==(source/HEADER).read_bytes()
    assert (prefix/ARCHIVE).read_bytes()==(source/ARCHIVE).read_bytes()
    work=report["work"]
    assert all(type(work.get(k)) is int and work[k]>=0 for k in WORK)
    assert work["materialFiles"]==2
    assert work["materialBytes"]==(prefix/HEADER).stat().st_size+(prefix/ARCHIVE).stat().st_size
    assert work["copiedFiles"]==copied and work["reusedFiles"]==reused and work["publicationCount"]==publications
    assert work["copiedBytes"]<=work["materialBytes"]
    if copied==0:assert work["copiedBytes"]==0
    if copied==2:assert work["copiedBytes"]==work["materialBytes"]
    return {"receipt":raw,"work":work}


def archive_identity(archive,actual_members):
    members=archive_members(archive.read_bytes())
    assert list(members)==["choose.obj","unused.obj"]
    assert all(data==actual_members[k].read_bytes() for k,data in members.items())
    evidence={}
    for member,symbol in (("choose.obj","choose_count"),("unused.obj","unused_count")):
        sections,symbols=read_tables(members[member])
        evidence[member]={"bytes":len(members[member]),"definition":exact_global(symbols,symbol,True)}
    return evidence


def consumer_calls(obj,archive):
    members=archive_members(archive.read_bytes())
    evidence=inspect_external_pair(obj.read_bytes(),members["choose.obj"],"choose_count")
    assert len(evidence["externalCallRelocations"])==2
    assert len({(r["section"],r["offset"]) for r in evidence["externalCallRelocations"]})==2
    return evidence
