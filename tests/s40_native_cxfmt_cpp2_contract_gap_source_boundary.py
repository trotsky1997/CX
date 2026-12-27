#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exact Cpp2 contracts two-phase gap ownership boundary."""
import argparse,json
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__)
p.add_argument("--before",type=Path,required=True)
p.add_argument("--directory",type=Path,required=True)
a=p.parse_args()
src=Path(__file__).resolve().parents[1]/"src/cxfmt_cpp2_contract_layout.cpp"
before=a.before.read_bytes();after=src.read_bytes()
assert len(before)==6120 and len(after)==6191
pairs=((b'#include "cxfmt_cpp2_contract_layout.hpp"\n', b'#include "cxfmt_cpp2_contract_layout.hpp"\n#include "cxfmt_owned_view.hpp"\n'), (b'if (!horizontal(layout.gaps[change.index])) return;', b'if (!horizontal(borrow_format_bytes(layout.gaps[change.index]))) return;'), (b'layout.gaps[change.index] = change.value;', b'layout.gaps[change.index] = own_format_bytes(change.value);'))
expected=before
for old,new in pairs:
    assert expected.count(old)==1
    expected=expected.replace(old,new)
assert after==expected
assert after.count(b"borrow_format_bytes(")==after.count(b"own_format_bytes(")==1
assert b"std::vector<std::string> gaps;" in (src.parent/"cxfmt_internal.hpp").read_bytes()
assert b"std::string_view value;" in before
guard=b"for (const auto& change : changes) {\n            if (!horizontal(borrow_format_bytes(layout.gaps[change.index]))) return;\n        }\n        for (const auto& change : changes)\n            layout.gaps[change.index] = own_format_bytes(change.value);"
assert after.count(guard)==1
same=b"std::find(style.macros.begin(), style.macros.end(), t.text) != style.macros.end()"
assert before.count(same)==after.count(same)==1
out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
result={"scope":"cxfmt-cpp2-contracts-two-phase-counted-gap-only","source":str(src),
        "sourceBeforeBytes":len(before),"sourceAfterBytes":len(after),"borrowSites":1,"ownedWrites":1,
        "allChecksBeforeWrites":True,"otherBytesIdentical":True,"nativeCompiles":0,"nativeLinks":0,"targetInvoked":False}
(out/"observation.json").write_text(json.dumps(result,indent=2)+"\n")
print(json.dumps(result))
