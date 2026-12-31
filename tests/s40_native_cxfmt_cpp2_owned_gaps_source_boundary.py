#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exact original Cpp2 view-to-owned gap source boundary; no compile."""
import argparse,json
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__)
p.add_argument("--before",type=Path,required=True)
p.add_argument("--directory",type=Path,required=True)
a=p.parse_args()
src=Path(__file__).resolve().parents[1]/"src/cxfmt_cpp2.cpp"
before=a.before.read_bytes();after=src.read_bytes()
assert len(before)==15577 and len(after)==15663
pairs=((b'#include "cxfmt_cpp2_contract_layout.hpp"\n', b'#include "cxfmt_cpp2_contract_layout.hpp"\n#include "cxfmt_owned_view.hpp"\n'), (b'out.gaps[i] = source.substr(begin, end - begin);', b'out.gaps[i] = own_format_bytes(source.substr(begin, end - begin));'), (b'if (d.gaps[i - first]) out.gaps[i] = *d.gaps[i - first];', b'if (d.gaps[i - first]) out.gaps[i] = own_format_bytes(*d.gaps[i - first]);'), (b'out.gaps.back() = newline;', b'out.gaps.back() = own_format_bytes(newline);'))
expected=before
for old,new in pairs:
    assert expected.count(old)==1
    expected=expected.replace(old,new)
assert after==expected and before.count(b"own_format_bytes(")==0 and after.count(b"own_format_bytes(")==3
# The distinct owner-to-view read stays unchanged, as do token guards,
# optional presence and final-newline predicates and existing owner moves.
for same in (b"!has_newline(out.gaps.back())",b"std::move(line.gaps[i])",b"out.gaps[i] = edit.replacement;"):
    assert before.count(same)==after.count(same)==1
layout=(src.parent/"cxfmt_internal.hpp").read_bytes()
assert b"std::vector<std::string> gaps;" in layout
assert b"std::vector<std::optional<std::string_view>> gaps;" in before
helper=(src.parent/"cxfmt_owned_view.hpp").read_bytes()
assert b"if (source.empty()) return {};" in helper and b"std::string(source.data(), source.size())" in helper
out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
result={"scope":"cxfmt-cpp2-three-counted-owned-gap-writes-only","source":str(src),
        "sourceBeforeBytes":len(before),"sourceAfterBytes":len(after),"ownedGapWrites":3,
        "otherBytesIdentical":True,"nativeCompiles":0,"nativeLinks":0,"targetInvoked":False}
(out/"observation.json").write_text(json.dumps(result,indent=2)+"\n")
print(json.dumps(result))
