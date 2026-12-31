#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exact actual formatter utility and counted macro membership source boundary."""
import argparse,json
from pathlib import Path
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--before",type=Path,required=True);p.add_argument("--directory",type=Path,required=True)
    a=p.parse_args();root=Path(__file__).resolve().parents[1];out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
    roles={'src/cxfmt_markdown.cpp': {'#include <vector>\n': '#include <vector>\n#include <utility>\n'}, 'src/cxfmt_cpp29_requires_groups.cpp': {'if (std::find(style.macros.begin(), style.macros.end(), s) != style.macros.end()) return true;': 'for (const auto& configured : style.macros)\n        if (borrow_format_bytes(configured) == s) return true;'}}
    rows=[]
    for rel,changes in roles.items():
        old=(a.before/rel).read_text();expected=old
        for source,replacement in changes.items():
            assert expected.count(source)==1;expected=expected.replace(source,replacement)
        assert (root/rel).read_text()==expected
        rows.append({"source":rel,"oldBytes":len(old.encode()),"newBytes":len(expected.encode()),"exactChanges":len(changes)})
    assert sum(x["exactChanges"] for x in rows)==2
    result={"scope":"actual-cxfmt-markdown-utility-requires-membership-boundary","rows":rows,
            "otherBytesIdentical":True,"compilerActions":0,"linkActions":0,"targetActions":0}
    (out/"observation.json").write_text(json.dumps(result,indent=2)+"\n");print(json.dumps(result))
if __name__=="__main__":main()
