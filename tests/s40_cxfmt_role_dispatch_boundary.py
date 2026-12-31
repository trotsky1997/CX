#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exact source-private layout role dispatch/body movement boundary."""
import argparse,json
from pathlib import Path
def main():
    p=argparse.ArgumentParser()
    for name in ("root","before","observation"):
        p.add_argument("--"+name,type=Path,required=True)
    a=p.parse_args();root=a.root.resolve(strict=True);before=a.before.resolve(strict=True)
    path="src/cxfmt_cpp.cpp";old=(before/path).read_bytes();new=(root/path).read_bytes()
    closer=b"} // namespace\n\nLayout layout_cpp("
    assert old.count(closer)==1
    at=old.index(closer);prefix=old[:at];outer=old[at+len(b"} // namespace\n\n"):]
    block=b"    std::vector<bool> block(t.size(), false);\n"
    finish=b"    return out;\n}\n} // namespace cx::fmt::detail\n"
    assert outer.count(block)==1 and outer.endswith(finish)
    i=outer.index(block);body=outer[i:-len(finish)]
    needle=b"needs_space(t, links, i, cpp2 ? &*cpp2 : nullptr, angles ? &*angles : nullptr)"
    assert body.count(needle)==1
    moved=body.replace(needle,b"needs_space(t, links, i, cpp2, angles)")
    helper=b"""void layout_gaps(Layout& out, std::string_view source, Language language,
                 const Style& style, std::string_view newline, const Links& links,
                 const Cpp2Roles* cpp2, const TemplateAngles* angles) {
    const auto& t = out.document.tokens;
"""+moved+b"}\n"
    old_roles=b"""    std::optional<Cpp2Roles> cpp2;
    if (language == Language::cpp2) cpp2.emplace(t, links);
    std::optional<TemplateAngles> angles;
    if (language == Language::cpp) angles.emplace(t, links);
"""
    new_roles=b"""    // Each language-specific analysis has one lexical owner. The synchronous
    // gap pass borrows it and completes before that owner is destroyed.
    if (language == Language::cpp2) {
        const Cpp2Roles cpp2(t, links);
        layout_gaps(out, source, language, style, newline, links, &cpp2, nullptr);
    } else if (language == Language::cpp) {
        const TemplateAngles angles(t, links);
        layout_gaps(out, source, language, style, newline, links, nullptr, &angles);
    } else {
        layout_gaps(out, source, language, style, newline, links, nullptr, nullptr);
    }
"""
    assert outer[:i].endswith(old_roles)
    expected=prefix+helper+b"} // namespace\n\n"+outer[:i].replace(old_roles,new_roles)+finish
    assert new==expected and b"std::optional<Cpp2Roles>" not in new and b"std::optional<TemplateAngles>" not in new
    assert new.count(b"const Cpp2Roles cpp2(t, links);")==1 and new.count(b"const TemplateAngles angles(t, links);")==1
    assert new.count(b"layout_gaps(out, source, language, style, newline, links, ")==3
    result={"scope":"cp58-original-layout-synchronous-role-dispatch","source":path,"oldBytes":len(old),
        "newBytes":len(new),"movedOriginalBodyBytes":len(body),"movedBodyOnlyChangedPointerCall":True,
        "retainedRoleDefinitions":2,"roleConstructionBranches":2,"synchronousDispatchBranches":3,
        "retainedPriorOtherSourceBytes":True,"compilerInvocations":0,"links":0,"targets":0}
    a.observation.parent.mkdir(parents=True,exist_ok=True)
    a.observation.write_text(json.dumps(result,indent=2)+"\n")
    print("Actual original layout role dispatch source boundary PASS")
if __name__=="__main__":main()
