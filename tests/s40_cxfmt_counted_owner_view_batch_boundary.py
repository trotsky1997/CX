#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exact actual formatter owner/view source-boundary only, no compiler."""
import argparse,json
from pathlib import Path

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--before",type=Path,required=True);p.add_argument("--directory",type=Path,required=True)
    a=p.parse_args();root=Path(__file__).resolve().parents[1];out=a.directory.resolve()
    out.mkdir(parents=True,exist_ok=False)
    roles={'src/cxfmt_markdown.cpp': {'std::string out(s);': 'std::string out = detail::own_format_bytes(s);'}, 'src/cxfmt_cpp29_requires_groups.cpp': {'scan(l.gaps[k]);': 'scan(borrow_format_bytes(l.gaps[k]));'}, 'src/cxfmt_capnp.cpp': {'return std::string(fallback.empty() ? (source.find("\\r\\n") != std::string_view::npos ? "\\r\\n" : "\\n") : fallback);': 'return own_format_bytes(fallback.empty() ? (source.find("\\r\\n") != std::string_view::npos ? "\\r\\n" : "\\n") : fallback);', 'return std::string(source.substr(begin, end - begin));': 'return own_format_bytes(source.substr(begin, end - begin));'}}
    rows=[]
    for rel,changes in roles.items():
        old=(a.before/rel).read_text();expected=old
        anchor='#include "cxfmt_ascii.hpp"\n'
        assert expected.count(anchor)==1 and '#include "cxfmt_owned_view.hpp"' not in expected
        expected=expected.replace(anchor,anchor+'#include "cxfmt_owned_view.hpp"\n')
        for source,replacement in changes.items():
            assert expected.count(source)==1
            expected=expected.replace(source,replacement)
        assert (root/rel).read_text()==expected
        rows.append({"source":rel,"oldBytes":len(old.encode()),"newBytes":len(expected.encode()),"exactCalls":len(changes)})
    assert sum(x["exactCalls"] for x in rows)==4
    result={"scope":"actual-cxfmt-counted-owner-view-batch-boundary","rows":rows,
            "otherBytesIdentical":True,"compilerActions":0,"linkActions":0,"targetActions":0}
    (out/"observation.json").write_text(json.dumps(result,indent=2)+"\n");print(json.dumps(result))
if __name__=="__main__":main()
