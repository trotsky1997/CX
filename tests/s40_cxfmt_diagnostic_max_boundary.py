#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exact original formatter diagnostic scalar compare boundary."""
import argparse,json
from pathlib import Path

def main():
    p=argparse.ArgumentParser()
    for name in ("root","before","observation"):
        p.add_argument("--"+name,type=Path,required=True)
    a=p.parse_args()
    root=a.root.resolve(strict=True);before=a.before.resolve(strict=True)
    source="src/cxfmt.cpp"
    old=(before/source).read_bytes();new=(root/source).read_bytes()
    needle=b"        result.diagnostics.push_back(detail::diagnostic(source, std::move(code), std::move(message), begin, std::max(begin, end)));\n"
    replacement=b"        result.diagnostics.push_back(detail::diagnostic(source, std::move(code), std::move(message), begin, begin < end ? end : begin));\n"
    assert old.count(needle)==1 and old.count(b"std::max(")==1
    assert new==old.replace(needle,replacement)
    context=b"    auto error = [&](std::string code, std::string message, std::size_t begin, std::size_t end) {\n        result.ok = false;\n"
    assert context+needle in old and context+replacement in new
    assert b"std::size_t begin, std::size_t end) {\n    return {std::move(code), std::move(message), {begin, end}, position_at(source, begin), true};\n}" in new
    result={"scope":"cp79-original-cxfmt-diagnostic-size-compare","source":source,"oldBytes":len(old),"newBytes":len(new),"replacementCalls":1,"otherBytesIdentical":True,"sizeValueOperandsExact":True,"diagnosticConsumerByValueExact":True,"compilerInvocations":0,"links":0,"targets":0}
    a.observation.parent.mkdir(parents=True,exist_ok=True)
    a.observation.write_text(json.dumps(result,indent=2)+"\n")
    print("Actual original formatter diagnostic size compare boundary PASS")

if __name__=="__main__":main()
