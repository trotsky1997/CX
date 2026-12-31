#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exact original Cpp2 guarded final newline owner-borrow boundary."""
import argparse,json
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__)
p.add_argument("--before",type=Path,required=True)
p.add_argument("--directory",type=Path,required=True)
a=p.parse_args()
src=Path(__file__).resolve().parents[1]/"src/cxfmt_cpp2.cpp"
before=a.before.read_bytes();after=src.read_bytes()
old=b"!has_newline(out.gaps.back())";new=b"!has_newline(borrow_format_bytes(out.gaps.back()))"
assert len(before)==15664 and len(after)==15685
assert before.count(old)==1 and new not in before and after==before.replace(old,new)
assert before.count(b"if (style.final_newline && "+old+b" &&")==after.count(b"if (style.final_newline && "+new+b" &&")==1
for same in (b'bool has_newline(std::string_view text)',b'out.gaps.resize(t.size() + 1);',b'out.gaps.back() = own_format_bytes(newline);',b'#include "cxfmt_owned_view.hpp"'):
    assert before.count(same)==after.count(same)==1
out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
result={"scope":"cxfmt-cpp2-final-newline-counted-borrow-only","source":str(src),
        "sourceBeforeBytes":len(before),"sourceAfterBytes":len(after),"borrowSites":1,
        "guardsAndOtherBytesIdentical":True,"nativeCompiles":0,"nativeLinks":0,"targetInvoked":False}
(out/"observation.json").write_text(json.dumps(result,indent=2)+"\n")
print(json.dumps(result))
