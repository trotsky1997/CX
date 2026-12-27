#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exact current original Cpp2 source boundary; no compile."""
import argparse,json
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__)
p.add_argument("--before",type=Path,required=True)
p.add_argument("--directory",type=Path,required=True)
a=p.parse_args()
src=Path(__file__).resolve().parents[1]/"src/cxfmt_cpp2.cpp"
before=a.before.read_bytes();after=src.read_bytes()
anchor=b"#include <string_view>\n"
addition=b"#include <utility>\n"
assert len(before)==15558 and len(after)==15577 and before.count(anchor)==1
assert addition not in before and after.count(addition)==1
assert after==before.replace(anchor,anchor+addition)
move=b"out.gaps[first + i] = std::move(line.gaps[i]);"
assert before.count(move)==after.count(move)==1
assert before.count(b"std::move(")==after.count(b"std::move(")==1
out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
result={"scope":"cxfmt-cpp2-direct-utility-only-source-boundary","source":str(src),
        "sourceBeforeBytes":len(before),"sourceAfterBytes":len(after),"addedBytes":len(addition),
        "unaryMoveSites":1,"bodyByteIdentical":True,"nativeCompiles":0,"nativeLinks":0,"targetInvoked":False}
(out/"observation.json").write_text(json.dumps(result,indent=2)+"\n")
print(json.dumps(result))
