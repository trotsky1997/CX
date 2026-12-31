#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exact original include-sort counted line reconstruction owner boundary."""
import argparse,json
from pathlib import Path

def main():
    p=argparse.ArgumentParser()
    for name in ("root","before","observation"):
        p.add_argument("--"+name,type=Path,required=True)
    a=p.parse_args()
    root=a.root.resolve(strict=True);before=a.before.resolve(strict=True)
    source="src/cxfmt_includes.cpp";helper="src/cxfmt_owned_view.hpp";role="src/cxfmt_include_order.hpp"
    observer="tests/s40_native_cxfmt_module_imports_frontier_cli.py"
    old=(before/source).read_bytes();new=(root/source).read_bytes()
    expected=old
    pairs=[
        (b'#include "cxfmt_include_order.hpp"\n',b'#include "cxfmt_include_order.hpp"\n#include "cxfmt_owned_view.hpp"\n'),
        (b"            replacement.append(source.substr(line.begin, line.content_end - line.begin));\n",b"            detail::append_format_bytes(replacement, source.substr(line.begin, line.content_end - line.begin));\n"),
        (b"            replacement.append(source.substr(position.content_end, position.end - position.content_end));\n",b"            detail::append_format_bytes(replacement, source.substr(position.content_end, position.end - position.content_end));\n"),
        (b"        if (replacement != source.substr(begin, end - begin))\n",b"        if (detail::borrow_format_bytes(replacement) != source.substr(begin, end - begin))\n")]
    for needle,replacement in pairs:
        assert expected.count(needle)==1
        expected=expected.replace(needle,replacement)
    assert new==expected and len(old)==4954
    assert b"        detail::include_order::stable_order(ordered);\n        std::string replacement;\n        replacement.reserve(end - begin);\n" in new
    assert b"            const auto& line = ordered[offset];\n            const auto& position = lines[i + offset];\n" in new
    assert b"            // Keep line separators at their original positions, including an\n            // absent final newline, rather than attaching them to moved headers.\n" in new
    assert pairs[3][1]+b"            result.edits.push_back({{begin, end}, std::move(replacement)});\n" in new
    for f in (helper,role):
        assert (root/f).read_bytes()==(before/f).read_bytes()
    actual=(root/helper).read_bytes()
    assert b"inline void append_format_bytes(std::string& destination, std::string_view source) {\n    if (!source.empty()) destination.append(source.data(), source.size());\n}" in actual
    assert b"inline std::string_view borrow_format_bytes(const std::string& source) noexcept {\n    return std::string_view(source.data(), source.size());\n}" in actual
    previous=(before/observer).read_bytes()
    old_size=b'"include-sort":'+str(len(old)).encode()+b'}[a.unit] and a.core_observation'
    new_size=b'"include-sort":'+str(len(new)).encode()+b'}[a.unit] and a.core_observation'
    assert previous.count(old_size)==1 and (root/observer).read_bytes()==previous.replace(old_size,new_size)
    result={"scope":"cp102-original-cxfmt-includes-counted-reconstruct","source":source,"oldBytes":len(old),"newBytes":len(new),
      "directInclude":1,"countedAppends":2,"completedOwnerCompareBorrow":1,"sameReserveAndLineSeparators":True,
      "sameConditionalMove":True,"existingHelperAndStableRoleExact":True,"otherBytesIdentical":True,
      "observerOnlyExactSourceExtentRefresh":True,"compilerInvocations":0,"links":0,"targets":0}
    a.observation.parent.mkdir(parents=True,exist_ok=True)
    a.observation.write_text(json.dumps(result,indent=2)+"\n")
    print("Actual original include-sort counted reconstruction ownership boundary PASS")

if __name__=="__main__":main()
