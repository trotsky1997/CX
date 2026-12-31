#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exact independent original Cpp2 provider role boundaries."""
import argparse,json
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__)
p.add_argument("--role",choices=("imports","contracts","params"),required=True)
p.add_argument("--before",type=Path,required=True)
p.add_argument("--directory",type=Path,required=True)
a=p.parse_args()
spec={'imports': ('src/cxfmt_cpp2_import_layout.cpp', 8055, 8065, ((b'gap = std::string(newline) + std::string(newline) + gap.substr(last + 1);', b'gap = own_format_bytes(newline) + own_format_bytes(newline) + gap.substr(last + 1);'),)), 'contracts': ('src/cxfmt_cpp2_contract_layout.cpp', 6212, 6216, ((b'    if (std::find(style.macros.begin(), style.macros.end(), t.text) != style.macros.end())\n        return true;', b'    for (const auto& configured : style.macros)\n        if (borrow_format_bytes(configured) == t.text) return true;'),)), 'params': ('src/cxfmt_cpp2_parameter_modes.cpp', 7069, 7142, ((b'    if (source.substr(begin, end - begin) != wanted)\n        changes.push_back({begin, end, own_format_bytes(wanted)});', b'    if (source.substr(begin, end - begin) != wanted) {\n        // Adjacent token gaps are generated strictly in source order.\n        if (!changes.empty() && (begin <= changes.back().begin || begin < changes.back().end))\n            return false;\n        changes.push_back({begin, end, own_format_bytes(wanted)});\n    }'), (b'    std::sort(changes.begin(), changes.end(), [](const Change& a, const Change& b) {\n        return a.begin < b.begin;\n    });\n', b'')))}
relative,size_before,size_after,pairs=spec[a.role]
src=Path(__file__).resolve().parents[1]/relative
before=a.before.read_bytes();after=src.read_bytes()
assert len(before)==size_before and len(after)==size_after
expected=before
for old,new in pairs:
    assert expected.count(old)==1
    expected=expected.replace(old,new)
assert after==expected
if a.role=="imports":
    assert after.count(b"own_format_bytes(newline)")==2
    assert before.count(b"gap.substr(last + 1)")==after.count(b"gap.substr(last + 1)")==1
elif a.role=="contracts":
    assert after.count(b"borrow_format_bytes(configured) == t.text")==1
    assert before.count(b"if (!word(t)) return false;")==after.count(b"if (!word(t)) return false;")==1
else:
    old_calls=[line.strip() for line in before.decode().splitlines() if "add_gap(source," in line]
    new_calls=[line.strip() for line in after.decode().splitlines() if "add_gap(source," in line]
    assert old_calls==new_calls==['if (open != 2 || !add_gap(source, tokens[open - 2], tokens[open - 1], "", changes) ||', '!add_gap(source, tokens[open - 1], tokens[open], " ", changes)) return result;', 'if (!add_gap(source, tokens[open], tokens[open + 1], "", changes)) return result;', 'if ((explicit_mode && !add_gap(source, tokens[segment], tokens[parameter], " ", changes)) ||', '!add_gap(source, tokens[parameter], tokens[parameter + 1], "", changes) ||', '!add_gap(source, tokens[parameter + 1], tokens[parameter + 2], " ", changes))', 'if (!add_gap(source, tokens[equal - 1], tokens[equal], " ", changes) ||', 'equal + 1 == i || !add_gap(source, tokens[equal], tokens[equal + 1], " ", changes))', 'if (!add_gap(source, tokens[i - 1], tokens[i], "", changes) ||', '!add_gap(source, tokens[i], tokens[i + 1], " ", changes)) return result;', 'if (!saw_mode || !add_gap(source, tokens[close - 1], tokens[close], "", changes)) return {};', '!add_gap(source, tokens[close], tokens[close + 1], " ", changes)) return {};']
    assert before.count(b"std::sort(")==1 and b"std::sort(" not in after
    assert after.count(b"begin <= changes.back().begin || begin < changes.back().end")==1
    assert before.count(b"change.begin < result.edits.back().range.end")==after.count(b"change.begin < result.edits.back().range.end")==1
    # Production lexer owns actual sequential nonempty source spans. The
    # unchanged planner rejects protected tokens and uses adjacent pairs.
    lexer=(src.parent/"cxfmt_lexer.cpp").read_bytes()
    assert b"const auto begin = p;" in lexer and b"while (p < size)" in lexer
    assert b"doc.tokens.push_back({kind, begin, end, source.substr(begin, end-begin), disabled});" in lexer
out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
result={"scope":"cxfmt-cpp2-provider-next-role-only","role":a.role,"source":str(src),
        "sourceBeforeBytes":len(before),"sourceAfterBytes":len(after),"otherBytesIdentical":True,
        "orderedAdjacentGapCalls":len(old_calls) if a.role=="params" else 0,
        "nativeCompiles":0,"nativeLinks":0,"targetInvoked":False}
(out/"observation.json").write_text(json.dumps(result,indent=2)+"\n")
print(json.dumps(result))
