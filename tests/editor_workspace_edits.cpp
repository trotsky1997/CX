// SPDX-License-Identifier: Apache-2.0
#include "editor_workspace_edits.hpp"
#include <cassert>

using namespace cx::editor;

int main() {
    const Json documents = {{"file:///a.cpp", {{"text", "abcd\n"}, {"version", 7}}},
                            {"file:///b.cpp", {{"text", "wxyz\n"}, {"version", 2}}}};
    const Json input = {{"documentChanges", Json::array({
        {{"textDocument", {{"uri", "file:///b.cpp"}, {"version", 2}}},
         {"edits", Json::array({{{"range", {{"start", {{"line", 0}, {"character", 3}}}, {"end", {{"line", 0}, {"character", 4}}}}}, {"newText", "Q"}}})}},
        {{"textDocument", {{"uri", "file:///a.cpp"}, {"version", 7}}},
         {"edits", Json::array({
             {{"range", {{"start", {{"line", 0}, {"character", 2}}}, {"end", {{"line", 0}, {"character", 3}}}}}, {"newText", "C"}},
             {{"range", {{"start", {{"line", 0}, {"character", 0}}}, {"end", {{"line", 0}, {"character", 1}}}}}, {"newText", "A"}}
         })}}
    })}};
    const auto planned = plan_workspace_edit(input, documents);
    assert(planned["documentChanges"].size() == 2);
    assert(planned["documentChanges"][0]["textDocument"]["uri"] == "file:///a.cpp");
    assert(planned["documentChanges"][0]["edits"][0]["newText"] == "A");
    assert(planned["documentChanges"][0]["edits"][1]["newText"] == "C");
    assert(planned["documentChanges"][1]["textDocument"]["uri"] == "file:///b.cpp");

    bool stale_rejected = false;
    try {
        auto stale = input;
        stale["documentChanges"][0]["textDocument"]["version"] = 1;
        (void)plan_workspace_edit(stale, documents);
    } catch (const RpcFault&) { stale_rejected = true; }
    assert(stale_rejected);

    bool overlap_rejected = false;
    try {
        Json overlap = {{"documentChanges", Json::array({
            {{"textDocument", {{"uri", "file:///a.cpp"}, {"version", 7}}},
             {"edits", Json::array({
                 {{"range", {{"start", {{"line", 0}, {"character", 0}}}, {"end", {{"line", 0}, {"character", 2}}}}}, {"newText", "x"}},
                 {{"range", {{"start", {{"line", 0}, {"character", 1}}}, {"end", {{"line", 0}, {"character", 3}}}}}, {"newText", "y"}}
             })}}
        })}};
        (void)plan_workspace_edit(overlap, documents);
    } catch (const RpcFault&) { overlap_rejected = true; }
    assert(overlap_rejected);

    bool rename_rejected = false;
    try {
        Json rename = {{"documentChanges", Json::array({{{"kind", "rename"}, {"oldUri", "file:///a.cpp"}, {"newUri", "file:///c.cpp"}}})}};
        (void)plan_workspace_edit(rename, documents);
    } catch (const RpcFault&) { rename_rejected = true; }
    assert(rename_rejected);

    Json rename = {{"documentChanges", Json::array({{{"kind", "rename"}, {"oldUri", "file:///a.cpp"}, {"newUri", "file:///c.cpp"}}})}};
    const auto renamed = plan_workspace_edit(rename, documents, {"file:///a.cpp"});
    assert(renamed["documentChanges"][0]["kind"] == "rename");
    assert(renamed["documentChanges"][0]["newUri"] == "file:///c.cpp");
}
