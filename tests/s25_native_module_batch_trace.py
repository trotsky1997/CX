#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Observe actual Native batch, link and target process boundaries."""
from pathlib import Path

from s01_native_first_dogfood_cli import absolute,flag_path,exec_receipts,FORBIDDEN


def batch_trace(raw,cx,cxc,root,expect_batch,linked,executed,expect_scans=0):
    rows=exec_receipts(raw)
    assert not any("connect(" in line and ("AF_INET" in line or "AF_INET6" in line)
                   for line in raw.splitlines()),raw
    batches,links,apps,queries,scans=[],[],[],[],[]
    assert sum(absolute(r["exe"],root)==cx for r in rows)==1,rows
    for row in rows:
        exe=absolute(row["exe"],root)
        argv=row["argv"]
        assert not FORBIDDEN.search(exe.name),row
        if exe==cx:
            assert "--offline" in argv
        elif exe==cxc:
            if any(a.startswith("--module-batch=") or a=="--module-batch" for a in argv):
                assert "--backend=native" in argv and "--compile-device=cpu" in argv
                assert "-c" in argv and "--strict" not in argv and "-o" not in argv
                assert f"--sysroot={cxc.parent.parent/'sysroot'}" in argv
                assert not any(a.endswith((".cpp",".cppm")) for a in argv)
                assert not any(a.startswith(("--module-provider=","--module-import=","-fmodule-file","-fmodule-mapper")) for a in argv)
                batches.append({"request":flag_path(argv,"--module-batch",root),
                                "facts":flag_path(argv,"--module-batch-facts",root)})
            elif "--linker=cxclinker" in argv:
                assert "--backend=native" in argv and f"--sysroot={cxc.parent.parent/'sysroot'}" in argv
                assert not any(a.endswith(".bmi") for a in argv)
                links.append({"inputs":[absolute(a,root) for a in argv if a.endswith((".o",".obj"))],
                              "output":flag_path(argv,"-o",root)})
            elif "-fdeps-format=p1689r5" in argv:
                assert "--backend=native" in argv and "-E" in argv and "-c" not in argv,row
                scans.append(row)
            else:
                assert "-c" not in argv and any(a in argv for a in ("--version","sdk")),row
                queries.append(row)
        else:
            assert exe.is_relative_to(root) and exe.name=="consumer",row
            apps.append(exe)
    assert len(batches)==int(expect_batch) and len(links)==int(linked) and len(apps)==int(executed),rows
    assert len(scans)==expect_scans,rows
    return {"batches":batches,"links":links,"apps":apps,"queries":len(queries),"scans":len(scans)}
