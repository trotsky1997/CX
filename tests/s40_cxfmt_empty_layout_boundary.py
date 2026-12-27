#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exact original layout empty-token owner conversion source boundary."""
import argparse,json
from pathlib import Path
def main():
    p=argparse.ArgumentParser()
    for name in ("root","before","observation"):
        p.add_argument("--"+name,type=Path,required=True)
    a=p.parse_args();root=a.root.resolve(strict=True);before=a.before.resolve(strict=True)
    source="src/cxfmt_cpp.cpp";helper="src/cxfmt_owned_view.hpp"
    old=(before/source).read_bytes();new=(root/source).read_bytes()
    needle=b"        out.gaps[0] = source.empty() ? std::string{} : std::string(source);\n"
    replacement=b"        out.gaps[0] = own_format_bytes(source);\n"
    assert old.count(needle)==1 and new==old.replace(needle,replacement)
    assert new.count(b'#include "cxfmt_owned_view.hpp"\n')==1
    assert b"    if (t.empty()) {\n"+replacement+b"        return out;\n    }" in new
    actual=(root/helper).read_bytes()
    assert actual==(before/helper).read_bytes()
    assert b"inline std::string own_format_bytes(std::string_view source) {\n    if (source.empty()) return {};\n    return std::string(source.data(), source.size());\n}" in actual
    result={"scope":"cp57-original-empty-token-owned-gap","source":source,"oldBytes":len(old),
            "newBytes":len(new),"replacementCalls":1,"otherBytesIdentical":True,
            "existingOwnedHelperExact":True,"existingEmptyBranchExact":True,
            "compilerInvocations":0,"links":0,"targets":0}
    a.observation.parent.mkdir(parents=True,exist_ok=True)
    a.observation.write_text(json.dumps(result,indent=2)+"\n")
    print("Actual original empty-token owned gap boundary PASS")
if __name__=="__main__":main()
