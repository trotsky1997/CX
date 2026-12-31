#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exact independent Cpp2 provider counted role source boundaries."""
import argparse,json
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__)
p.add_argument("--role",choices=("imports","contracts","params"),required=True)
p.add_argument("--before",type=Path,required=True)
p.add_argument("--directory",type=Path,required=True)
a=p.parse_args()
spec={'imports': ('src/cxfmt_cpp2_import_layout.cpp', 7960, 8055, ((b'#include "cxfmt_cpp2_import_layout.hpp"\n', b'#include "cxfmt_cpp2_import_layout.hpp"\n#include "cxfmt_owned_view.hpp"\n', 1), (b'whitespace(layout.gaps[i])', b'whitespace(borrow_format_bytes(layout.gaps[i]))', 2), (b'whitespace(gap) &&', b'whitespace(borrow_format_bytes(gap)) &&', 1)), 3, 0), 'contracts': ('src/cxfmt_cpp2_contract_layout.cpp', 6191, 6212, ((b'!multiline(layout.gaps[end])', b'!multiline(borrow_format_bytes(layout.gaps[end]))', 1),), 1, 0), 'params': ('src/cxfmt_cpp2_parameter_modes.cpp', 7032, 7069, ((b'#include "cxfmt_cpp2_parameter_modes.hpp"\n', b'#include "cxfmt_cpp2_parameter_modes.hpp"\n#include "cxfmt_owned_view.hpp"\n', 1), (b'changes.push_back({begin, end, std::string(wanted)});', b'changes.push_back({begin, end, own_format_bytes(wanted)});', 1)), 0, 1)}
relative,size_before,size_after,pairs,borrows,owns=spec[a.role]
src=Path(__file__).resolve().parents[1]/relative
before=a.before.read_bytes();after=src.read_bytes()
assert len(before)==size_before and len(after)==size_after
expected=before
for old,new,count in pairs:
    assert expected.count(old)==count
    expected=expected.replace(old,new)
assert after==expected
assert after.count(b"borrow_format_bytes(")-before.count(b"borrow_format_bytes(")==borrows
assert after.count(b"own_format_bytes(")-before.count(b"own_format_bytes(")==owns
assert after.count(b'#include "cxfmt_owned_view.hpp"')==1
same={
"imports":(b"gap = std::string(newline) + std::string(newline) + gap.substr(last + 1);",b"layout.gaps[i].clear();",b'layout.gaps[i] = " ";'),
"contracts":(b"multiline(token.text)",b"std::find(style.macros.begin(), style.macros.end(), t.text) != style.macros.end()"),
"params":(b"if (begin > end || end > source.size()) return false;",b"if (source.substr(begin, end - begin) != wanted)",b"std::string replacement;")}[a.role]
for anchor in same:assert before.count(anchor)==after.count(anchor)==1
out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
result={"scope":"cxfmt-cpp2-provider-counted-role-only","role":a.role,"source":str(src),
        "sourceBeforeBytes":len(before),"sourceAfterBytes":len(after),"borrowSites":borrows,"ownedWrites":owns,
        "otherBytesIdentical":True,"nativeCompiles":0,"nativeLinks":0,"targetInvoked":False}
(out/"observation.json").write_text(json.dumps(result,indent=2)+"\n")
print(json.dumps(result))
