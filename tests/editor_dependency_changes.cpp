// SPDX-License-Identifier: Apache-2.0
#include "../src/editor_dependency_changes.hpp"
#include <algorithm>
#include <cassert>
using namespace cx;
using namespace cx::editor;
int main() {
    Session session;
    session.root = fs::absolute(path("editor-dependency-fixture"));
    const auto uri = [&](const char* name) { return document_file_uri(session.root / name); };
    const auto a = uri("a.cpp"), generated = uri("generated.cpp"), header = uri("api.hpp");
    session.documents[a] = {{"uri", a}, {"version", 5}, {"text", "unsaved source"}};
    session.provider_facts = {{"documents", {{a, {{"version", 5}}}}}, {"dependencyGraph", Json::array({
        {{"uri", a}, {"dependencies", Json::array({header})}},
        {{"uri", generated}, {"dependencies", Json::array({a})}}})}};
    session.snapshot = 8;
    const auto changed = editor_dependency_changes(session, Json::array({{{"uri", header}, {"type", 2}}}));
    assert(changed.at("changed") == true && session.snapshot == 9);
    const auto& closure = changed.at("dependencyClosure");
    for (const auto& expected : {a, header, generated}) assert(std::find(closure.begin(), closure.end(), Json(expected)) != closure.end());
    assert(session.provider_facts.empty() && session.documents.at(a).at("text") == "unsaved source");
    const auto unrelated = document_file_uri(session.root.parent_path() / "untracked.txt");
    assert(editor_dependency_changes(session, Json::array({{{"uri", unrelated}}})).at("changed") == false && session.snapshot == 9);
    const auto moved = uri("renamed.cpp");
    const auto rename = editor_file_operations(session, "workspace/didRenameFiles", {{"files", Json::array({{{"oldUri", a}, {"newUri", moved}}})}});
    assert(rename.at("diskMutated") == false && !session.documents.contains(a));
    assert(session.documents.at(moved).at("text") == "unsaved source" && session.documents.at(moved).at("version") == 5);
    const auto before = session.snapshot;
    bool duplicate = false;
    try { editor_file_operations(session, "workspace/didRenameFiles", {{"files", Json::array({
        {{"oldUri", moved}, {"newUri", a}}, {{"oldUri", moved}, {"newUri", generated}}})}}); }
    catch (const RpcFault&) { duplicate = true; }
    assert(duplicate && session.snapshot == before && session.documents.contains(moved));
    editor_file_operations(session, "workspace/didDeleteFiles", {{"files", Json::array({{{"uri", moved}}})}});
    assert(session.documents.at(moved).at("fileDeleted") == true && session.documents.at(moved).at("version") == 5);
    session.project_context = {{"projects", Json::array({{{"contexts", Json::array({{{"uri", moved},
        {"directory", u8(session.root)}, {"generatedInputs", Json::array({"input.schema"})}}})}}})}};
    session.provider_facts = {{"old", true}};
    const auto current = session.snapshot;
    const auto dependency = editor_dependency_changes(session, Json::array({{{"uri", uri("input.schema")}}}), false);
    assert(dependency.at("changed") == true && session.snapshot == current && session.provider_facts.empty());
}
