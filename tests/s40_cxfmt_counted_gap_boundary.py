#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exact original layout explicit counted gap ownership source boundary."""
import argparse,json
from pathlib import Path
def main():
    p=argparse.ArgumentParser()
    for name in ("root","before","observation"):
        p.add_argument("--"+name,type=Path,required=True)
    a=p.parse_args();root=a.root.resolve(strict=True);before=a.before.resolve(strict=True)
    source="src/cxfmt_cpp.cpp";helper="src/cxfmt_owned_view.hpp"
    old=(before/source).read_bytes();new=(root/source).read_bytes();expected=old
    replacements=[
        (b"        if (protected_gap) gap = old;\n",b"        if (protected_gap) gap = own_format_bytes(old);\n"),
        (b"    if (t.back().disabled || t.back().kind == Kind::opaque) out.gaps.back() = tail;\n",
         b"    if (t.back().disabled || t.back().kind == Kind::opaque) out.gaps.back() = own_format_bytes(tail);\n"),
        (b"    else if (t.back().kind == Kind::directive && !tail.empty()) out.gaps.back() = tail;\n",
         b"    else if (t.back().kind == Kind::directive && !tail.empty()) out.gaps.back() = own_format_bytes(tail);\n"),
        (b"    else if (style.final_newline) out.gaps.back() = newline;\n",
         b"    else if (style.final_newline) out.gaps.back() = own_format_bytes(newline);\n")]
    for needle,replacement in replacements:
        assert expected.count(needle)==1
        expected=expected.replace(needle,replacement)
    assert new==expected
    assert new.count(b'#include "cxfmt_owned_view.hpp"\n')==1
    actual=(root/helper).read_bytes()
    assert actual==(before/helper).read_bytes()
    assert b"inline std::string own_format_bytes(std::string_view source) {\n    if (source.empty()) return {};\n    return std::string(source.data(), source.size());\n}" in actual
    assert new.count(b"advance(out.gaps[i]); advance(now);")==1
    result={"scope":"cp62-original-counted-protected-and-tail-gap-ownership","source":source,
            "oldBytes":len(old),"newBytes":len(new),"replacementCalls":4,"otherBytesIdentical":True,
            "existingOwnedHelperExact":True,"protectedGapAndTailConditionsExact":True,
            "existingAdvanceUnchanged":True,"compilerInvocations":0,"links":0,"targets":0}
    a.observation.parent.mkdir(parents=True,exist_ok=True)
    a.observation.write_text(json.dumps(result,indent=2)+"\n")
    print("Actual original counted protected/tail gap ownership boundary PASS")
if __name__=="__main__":main()
