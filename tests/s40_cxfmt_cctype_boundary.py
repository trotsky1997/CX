#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exact removal of unused include in original formatter layout TU."""
import argparse,json,re
from pathlib import Path
def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ("root","before","observation"):
        p.add_argument("--"+name,type=Path,required=True)
    a=p.parse_args();root=a.root.resolve(strict=True);before=a.before.resolve(strict=True)
    path="src/cxfmt_cpp.cpp"
    old=(before/path).read_bytes();new=(root/path).read_bytes()
    dead=b"#include <cctype>\n"
    assert old.count(dead)==1 and new==old.replace(dead,b"")
    assert b"cctype" not in new
    # Both qualified and unqualified calls are caught. No ctype* provider
    # replacement, parser/layout body changes, or hidden alternate include.
    c_names=re.compile(rb"\b(?:isalnum|isalpha|isblank|iscntrl|isdigit|isgraph|islower|isprint|ispunct|isspace|isupper|isxdigit|tolower|toupper|isw[a-z]+|tow[a-z]+)\s*\(")
    assert not c_names.search(old) and not c_names.search(new)
    assert b"Layout layout_cpp(" in new and b"lex_cpp(source, style)" in new
    result={"scope":"cp52-original-cxfmt-layout-unused-cctype-boundary",
        "source":path,"oldBytes":len(old),"newBytes":len(new),"removedIncludeBytes":len(dead),
        "otherBytesIdentical":True,"ctypeCallsBefore":0,"ctypeCallsAfter":0,
        "layoutAndLexCallUnchanged":True,"compilerInvocations":0,
        "linkInvocations":0,"targetInvocations":0}
    a.observation.parent.mkdir(parents=True,exist_ok=True)
    a.observation.write_text(json.dumps(result,indent=2)+"\n")
    print("Actual original layout unused cctype source boundary PASS")
if __name__=="__main__":main()
