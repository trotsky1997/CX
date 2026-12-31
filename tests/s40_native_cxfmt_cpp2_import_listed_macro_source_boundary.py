#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exact Cpp2 import two configured macro membership source boundaries."""
import argparse,json
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__)
p.add_argument("--before",type=Path,required=True)
p.add_argument("--directory",type=Path,required=True)
a=p.parse_args()
src=Path(__file__).resolve().parents[1]/"src/cxfmt_cpp2_import_layout.cpp"
before=a.before.read_bytes();after=src.read_bytes()
assert len(before)==8065 and len(after)==8155
pairs=((b'bool protected_token(const Token& t, const Style& style) {', b'bool listed_macro(std::string_view text, const Style& style) {\n    for (const auto& configured : style.macros)\n        if (borrow_format_bytes(configured) == text) return true;\n    return false;\n}\n\nbool protected_token(const Token& t, const Style& style) {'), (b'std::find(style.macros.begin(), style.macros.end(), t.text) != style.macros.end()', b'listed_macro(t.text, style)'), (b'std::find(style.macros.begin(), style.macros.end(), t[j].text) != style.macros.end()', b'listed_macro(t[j].text, style)'))
expected=before
for old,new in pairs:
    assert expected.count(old)==1
    expected=expected.replace(old,new)
assert after==expected and before.count(b"std::find(")==2 and after.count(b"std::find(")==0
assert after.count(b"listed_macro(")==3 and after.count(b"borrow_format_bytes(configured) == text")==1
assert b"std::vector<std::string> macros;" in (src.parent/"cxfmt.hpp").read_bytes()
assert b"std::string_view text;" in (src.parent/"cxfmt_internal.hpp").read_bytes()
for same in (b"if (t.kind != Kind::word) return false;",b"if (!style.preserve_uppercase_macros) return false;",b"if (t[j].kind == Kind::word &&"):
    assert before.count(same)==after.count(same)==1
assert b"if (t[j].kind == Kind::word &&\n            listed_macro(t[j].text, style))\n            return Declaration::none;" in after
out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
result={"scope":"cxfmt-cpp2-import-two-listed-macro-memberships-only","source":str(src),
        "sourceBeforeBytes":len(before),"sourceAfterBytes":len(after),"membershipSites":2,
        "separateDeclarationGuard":True,"otherBytesIdentical":True,"nativeCompiles":0,"nativeLinks":0,"targetInvoked":False}
(out/"observation.json").write_text(json.dumps(result,indent=2)+"\n")
print(json.dumps(result))
