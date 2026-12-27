#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exact actual next formatter owner/move source boundary, no compiler."""
import argparse,json
from pathlib import Path

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--before",type=Path,required=True);p.add_argument("--directory",type=Path,required=True)
    a=p.parse_args();root=Path(__file__).resolve().parents[1];out=a.directory.resolve()
    out.mkdir(parents=True,exist_ok=False)
    roles={'src/cxfmt_markdown.cpp': {'Result out; out.text.assign(source);': 'Result out; out.text = detail::own_format_bytes(source);'}, 'src/cxfmt_cpp29_requires_groups.cpp': {'std::string s(nl);': 'std::string s = own_format_bytes(nl);'}, 'src/cxfmt_capnp.cpp': {'#include <vector>\n': '#include <vector>\n#include <utility>\n'}}
    rows=[]
    for rel,changes in roles.items():
        old=(a.before/rel).read_text();expected=old
        for source,replacement in changes.items():
            assert expected.count(source)==1
            expected=expected.replace(source,replacement)
        assert (root/rel).read_text()==expected
        rows.append({"source":rel,"oldBytes":len(old.encode()),"newBytes":len(expected.encode()),"exactChanges":len(changes)})
    assert sum(x["exactChanges"] for x in rows)==3
    result={"scope":"actual-cxfmt-next-counted-move-boundary","rows":rows,
            "otherBytesIdentical":True,"compilerActions":0,"linkActions":0,"targetActions":0}
    (out/"observation.json").write_text(json.dumps(result,indent=2)+"\n");print(json.dumps(result))
if __name__=="__main__":main()
