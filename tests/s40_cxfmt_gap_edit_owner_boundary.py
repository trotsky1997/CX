#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exact original formatter gap borrow to counted Edit owner boundary."""
import argparse,json
from pathlib import Path

def main():
    p=argparse.ArgumentParser()
    for name in ("root","before","observation"):
        p.add_argument("--"+name,type=Path,required=True)
    a=p.parse_args()
    root=a.root.resolve(strict=True);before=a.before.resolve(strict=True)
    source="src/cxfmt.cpp";helper="src/cxfmt_owned_view.hpp";internal="src/cxfmt_internal.hpp";public="src/cxfmt.hpp"
    old=(before/source).read_bytes();new=(root/source).read_bytes()
    expected=old
    pairs=[
        (b"        std::string_view replacement = layout.gaps[i];\n",b"        std::string_view replacement = detail::borrow_format_bytes(layout.gaps[i]);\n"),
        (b"            Edit edit{{begin+prefix, end-suffix}, std::string(replacement.substr(prefix, replacement.size()-prefix-suffix))};\n",b"            Edit edit{{begin+prefix, end-suffix}, detail::own_format_bytes(replacement.substr(prefix, replacement.size()-prefix-suffix))};\n")]
    for needle,replacement in pairs:
        assert expected.count(needle)==1
        expected=expected.replace(needle,replacement)
    assert expected==new and b'#include "cxfmt_owned_view.hpp"\n' in old
    for f in (helper,internal,public):
        assert (root/f).read_bytes()==(before/f).read_bytes()
    assert b"std::vector<std::string> gaps;" in (root/internal).read_bytes()
    assert b"struct Edit { ByteRange range; std::string replacement; };" in (root/public).read_bytes()
    actual=(root/helper).read_bytes()
    assert b"inline std::string own_format_bytes(std::string_view source) {\n    if (source.empty()) return {};\n    return std::string(source.data(), source.size());\n}" in actual
    assert b"inline std::string_view borrow_format_bytes(const std::string& source) noexcept {\n    return std::string_view(source.data(), source.size());\n}" in actual
    assert b"std::string_view borrow_format_bytes(std::string&&)=delete;" in actual
    start=new.index(b"    for (std::size_t i = 0; i < layout.gaps.size(); ++i) {\n")
    end=new.index(b"    result.text = apply_edits(source, result.edits);",start)
    local=new[start:end]
    assert local.count(b"layout.gaps")==2 and local.count(pairs[0][1])==1 and local.count(pairs[1][1])==1
    assert b"                result.edits.push_back(std::move(edit));" in local
    result={"scope":"cp82-original-cxfmt-gap-edit-owner","source":source,"oldBytes":len(old),"newBytes":len(new),
      "borrowCalls":1,"ownershipCalls":1,"otherBytesIdentical":True,"existingHelperExact":True,
      "liveLayoutGapAndOwnedEditExact":True,"compilerInvocations":0,"links":0,"targets":0}
    a.observation.parent.mkdir(parents=True,exist_ok=True)
    a.observation.write_text(json.dumps(result,indent=2)+"\n")
    print("Actual original formatter gap borrow and Edit owner boundary PASS")

if __name__=="__main__":main()
