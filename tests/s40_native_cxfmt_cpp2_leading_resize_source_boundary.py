#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exact original Cpp2 bounded leading-gap truncation boundary."""
import argparse,json
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__)
p.add_argument("--before",type=Path,required=True)
p.add_argument("--directory",type=Path,required=True)
a=p.parse_args()
src=Path(__file__).resolve().parents[1]/"src/cxfmt_cpp2.cpp"
before=a.before.read_bytes();after=src.read_bytes()
old=b"leading.erase(last + 1);";new=b"leading.resize(last + 1);"
assert len(before)==15663 and len(after)==15664
assert before.count(old)==1 and new not in before and after==before.replace(old,new)
anchor=b"const auto last = leading.rfind('\\n');\n            if (last != std::string::npos) {\n                "
assert before.count(anchor+old)==after.count(anchor+new)==1
assert before.count(b"leading += indentation(style, line_depth);")==after.count(b"leading += indentation(style, line_depth);")==1
out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
result={"scope":"cxfmt-cpp2-leading-gap-bounded-resize-only","source":str(src),
        "sourceBeforeBytes":len(before),"sourceAfterBytes":len(after),"truncations":1,
        "nonNposGuardIdentical":True,"otherBytesIdentical":True,"nativeCompiles":0,"nativeLinks":0,"targetInvoked":False}
(out/"observation.json").write_text(json.dumps(result,indent=2)+"\n")
print(json.dumps(result))
