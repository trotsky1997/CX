#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Read-only trace and exact input mutation guards for local Native reuse."""
import os
from pathlib import Path

from s01_native_first_dogfood_cli import absolute,exec_receipts,flag_path,FORBIDDEN


def same_size_time_edit(path, old, new):
    original=path.read_bytes()
    stat=path.stat()
    assert original.count(old)==1 and len(old)==len(new)
    modified=original.replace(old,new)
    assert modified!=original and len(modified)==len(original)
    path.write_bytes(modified)
    os.utime(path,ns=(stat.st_atime_ns,stat.st_mtime_ns))
    after=path.stat()
    assert after.st_size==stat.st_size and after.st_mtime_ns==stat.st_mtime_ns
    assert path.read_bytes()==modified
    return original


def native_trace(raw,cx,cxc,root):
    rows=exec_receipts(raw)
    assert sum(absolute(r["exe"],root)==cx for r in rows)==1
    assert not any("connect(" in line and ("AF_INET" in line or "AF_INET6" in line)
                   for line in raw.splitlines()),raw
    compiles,links,targets,batches,queries=[],[],[],[],[]
    for row in rows:
        exe=absolute(row["exe"],root)
        argv=row["argv"]
        assert not FORBIDDEN.search(exe.name),row
        if exe==cx:
            assert "--offline" in argv
        elif exe==cxc:
            if any(a.startswith("--module-batch=") or a=="--module-batch" for a in argv):
                assert "-c" in argv and "--strict" not in argv and "--backend=native" in argv
                batches.append({"request":flag_path(argv,"--module-batch",root),"facts":flag_path(argv,"--module-batch-facts",root)})
            elif "-c" in argv:
                assert "--backend=native" in argv and "--compile-device=cpu" in argv
                assert f"--sysroot={cxc.parent.parent/'sysroot'}" in argv
                sources=[absolute(a,root) for a in argv if a.endswith((".cpp",".cppm"))]
                assert len(sources)==1 and sources[0].is_relative_to(root)
                assert all((not a.startswith("-fmodule-file") and not a.startswith("-fmodule-mapper")) for a in argv)
                compiles.append({"source":sources[0],"object":flag_path(argv,"-o",root),
                                 "strict":"--strict" in argv,"argv":argv})
            elif "--linker=cxclinker" in argv:
                assert "--backend=native" in argv and f"--sysroot={cxc.parent.parent/'sysroot'}" in argv
                links.append({"inputs":[absolute(a,root) for a in argv if a.endswith((".o",".obj"))],
                              "object":flag_path(argv,"-o",root)})
            else:
                assert any(a in argv for a in ("--version","sdk","module")),row
                queries.append(row)
        else:
            assert exe.is_relative_to(root) and exe.name in ("increment","strict-check","consumer"),row
            targets.append(exe)
    return {"compiles":compiles,"links":links,"targets":targets,"batches":batches,"queries":len(queries)}


def expected_trace(trace, sources, links, targets, batches=0, strict=False):
    assert len(trace["compiles"])==len(sources)
    assert {r["source"] for r in trace["compiles"]}==set(sources)
    assert all(r["strict"] is strict for r in trace["compiles"])
    assert len(trace["links"])==links and len(trace["targets"])==targets and len(trace["batches"])==batches
    return trace
