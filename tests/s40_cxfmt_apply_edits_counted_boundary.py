#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exact actual formatter apply_edits counted append boundary."""
import argparse,json
from pathlib import Path
def main():
    p=argparse.ArgumentParser()
    for name in ("root","before","observation"):
        p.add_argument("--"+name,type=Path,required=True)
    a=p.parse_args();root=a.root.resolve(strict=True);before=a.before.resolve(strict=True)
    source="src/cxfmt.cpp";helper="src/cxfmt_owned_view.hpp"
    old=(before/source).read_bytes();new=(root/source).read_bytes();expected=old
    pairs=[
        (b'#include "cxfmt_unified_diff.hpp"\n',b'#include "cxfmt_unified_diff.hpp"\n#include "cxfmt_owned_view.hpp"\n'),
        (b"        output.append(source.substr(previous, edit.range.begin-previous));",b"        detail::append_format_bytes(output, source.substr(previous, edit.range.begin-previous));"),
        (b"    output.append(source.substr(previous));",b"    detail::append_format_bytes(output, source.substr(previous));")]
    for needle,replacement in pairs:
        assert expected.count(needle)==1
        expected=expected.replace(needle,replacement)
    assert new==expected
    guard=b'        if (edit.range.begin < previous || edit.range.end < edit.range.begin || edit.range.end > source.size() ||\n            !boundary(source, edit.range.begin) || !boundary(source, edit.range.end))\n            throw std::invalid_argument("CXFMT edits must be ordered, disjoint UTF-8 byte ranges");\n'
    assert guard in old and guard in new
    assert b"        output += edit.replacement; previous = edit.range.end;\n" in old and b"        output += edit.replacement; previous = edit.range.end;\n" in new
    actual=(root/helper).read_bytes()
    assert actual==(before/helper).read_bytes()
    assert b"inline void append_format_bytes(std::string& destination, std::string_view source) {\n    if (!source.empty()) destination.append(source.data(), source.size());\n}" in actual
    result={"scope":"cp76-original-cxfmt-apply-edits-counted-append","source":source,
            "oldBytes":len(old),"newBytes":len(new),"newDirectIncludes":1,
            "replacementCalls":2,"otherBytesIdentical":True,"existingHelperExact":True,
            "existingValidationAndReplacementOrderExact":True,"compilerInvocations":0,"links":0,"targets":0}
    a.observation.parent.mkdir(parents=True,exist_ok=True)
    a.observation.write_text(json.dumps(result,indent=2)+"\n")
    print("Actual original formatter apply_edits counted boundary PASS")
if __name__=="__main__":main()
