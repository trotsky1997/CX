#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exact original formatter result-owned source and markdown failure boundary."""
import argparse,json
from pathlib import Path

def main():
    p=argparse.ArgumentParser()
    for name in ("root","before","observation"):
        p.add_argument("--"+name,type=Path,required=True)
    a=p.parse_args()
    root=a.root.resolve(strict=True);before=a.before.resolve(strict=True)
    source="src/cxfmt.cpp";helper="src/cxfmt_owned_view.hpp";header="src/cxfmt.hpp"
    old=(before/source).read_bytes();new=(root/source).read_bytes()
    expected=old
    pairs=[
        (b"    result.text = source;\n",b"    result.text = detail::own_format_bytes(source);\n"),
        (b"        if (!markdown.ok) { markdown.text = source; markdown.edits.clear(); return markdown; }\n",b"        if (!markdown.ok) { markdown.text = detail::own_format_bytes(source); markdown.edits.clear(); return markdown; }\n")]
    for needle,replacement in pairs:
        assert expected.count(needle)==1
        expected=expected.replace(needle,replacement)
    assert expected==new
    assert b'#include "cxfmt_owned_view.hpp"\n' in old
    assert new.index(pairs[0][1]) < new.index(b"    if (source.size() > 32u*1024*1024)")
    assert new.index(pairs[0][1]) < new.index(b"    if (auto bad = invalid_utf8(source))")
    assert (root/header).read_bytes()==(before/header).read_bytes()
    assert b"struct Result {" in (root/header).read_bytes() and b"std::string text;" in (root/header).read_bytes()
    actual=(root/helper).read_bytes()
    assert actual==(before/helper).read_bytes()
    assert b"inline std::string own_format_bytes(std::string_view source) {\n    if (source.empty()) return {};\n    return std::string(source.data(), source.size());\n}" in actual
    result={"scope":"cp78-original-cxfmt-result-owner","source":source,"oldBytes":len(old),"newBytes":len(new),"replacementCalls":2,"otherBytesIdentical":True,"existingHelperExact":True,"existingResultTypeExact":True,"initialCopyBeforeValidationExact":True,"markdownFailureClearAndReturnExact":True,"compilerInvocations":0,"links":0,"targets":0}
    a.observation.parent.mkdir(parents=True,exist_ok=True)
    a.observation.write_text(json.dumps(result,indent=2)+"\n")
    print("Actual original formatter result ownership boundary PASS")

if __name__=="__main__":main()
