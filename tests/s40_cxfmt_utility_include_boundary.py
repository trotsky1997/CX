#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exact direct utility dependency for actual formatter move."""
import argparse,json
from pathlib import Path
def main():
    p=argparse.ArgumentParser()
    for name in ("root","before","observation"):
        p.add_argument("--"+name,type=Path,required=True)
    a=p.parse_args();root=a.root.resolve(strict=True);before=a.before.resolve(strict=True)
    source="src/cxfmt_cpp.cpp"
    old=(before/source).read_bytes();new=(root/source).read_bytes()
    needle=b"#include <limits>\n";added=b"#include <utility>\n"
    assert old.count(needle)==1 and added not in old and new==old.replace(needle,needle+added)
    assert new.count(added)==1 and old.count(b"std::move(")==new.count(b"std::move(")==1
    assert b"        out.gaps[i] = std::move(gap);\n" in old
    assert b"        advance(out.gaps[i]); advance(now);\n" in new
    result={"scope":"cp65-original-cxfmt-direct-utility-dependency","source":source,
            "oldBytes":len(old),"newBytes":len(new),"newDirectIncludes":1,
            "existingMoveCallIdentical":True,"otherBytesIdentical":True,
            "compilerInvocations":0,"links":0,"targets":0}
    a.observation.parent.mkdir(parents=True,exist_ok=True)
    a.observation.write_text(json.dumps(result,indent=2)+"\n")
    print("Actual original formatter direct utility include boundary PASS")
if __name__=="__main__":main()
