#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exact original formatter core direct utility dependency."""
import argparse,json
from pathlib import Path
def main():
    p=argparse.ArgumentParser()
    for name in ("root","before","observation"):
        p.add_argument("--"+name,type=Path,required=True)
    a=p.parse_args();root=a.root.resolve(strict=True);before=a.before.resolve(strict=True)
    source="src/cxfmt.cpp"
    old=(before/source).read_bytes();new=(root/source).read_bytes()
    needle=b"#include <stdexcept>\n";added=b"#include <utility>\n"
    assert old.count(needle)==1 and added not in old and new==old.replace(needle,needle+added)
    assert new.count(added)==1 and old.count(b"std::move(")==new.count(b"std::move(")==6
    assert b"return {std::move(code), std::move(message), {begin, end}, position_at(source, begin), true};" in new
    result={"scope":"cp75-original-cxfmt-core-direct-utility","source":source,
            "oldBytes":len(old),"newBytes":len(new),"newDirectIncludes":1,
            "existingMoveCalls":6,"otherBytesIdentical":True,"compilerInvocations":0,"links":0,"targets":0}
    a.observation.parent.mkdir(parents=True,exist_ok=True)
    a.observation.write_text(json.dumps(result,indent=2)+"\n")
    print("Actual original formatter core direct utility include boundary PASS")
if __name__=="__main__":main()
