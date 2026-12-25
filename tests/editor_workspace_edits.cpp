// SPDX-License-Identifier: Apache-2.0
#include "editor_workspace_edits.hpp"
#include <cassert>
#include <limits>

using namespace cx::editor;
using cx::Json;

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

    const auto change = [](const char* uri, int begin, int end, const char* text) {
        return Json{{"textDocument", {{"uri", uri}, {"version", 7}}},
            {"edits", Json::array({{{"range", {{"start", {{"line", 0}, {"character", begin}}},
                                                  {"end", {{"line", 0}, {"character", end}}}}},
                                  {"newText", text}}})}};
    };
    const Json aliases{{"documentChanges", Json::array({
        change("file://localhost/a.cpp", 2, 3, "C"),
        change("file:///a.cpp", 0, 1, "A")
    })}};
    const auto merged = plan_workspace_edit(aliases, documents);
    assert(merged["documentChanges"].size() == 1);
    assert(merged["documentChanges"][0]["textDocument"]["uri"] == "file:///a.cpp");
    assert(merged["documentChanges"][0]["edits"].size() == 2);
    assert(merged["documentChanges"][0]["edits"][0]["newText"] == "A");
    assert(merged["documentChanges"][0]["edits"][1]["newText"] == "C");
    bool alias_overlap = false;
    try {
        const Json conflict{{"documentChanges", Json::array({
            change("file://localhost/a.cpp", 0, 3, "X"),
            change("file:///a.cpp", 1, 2, "Y")
        })}};
        (void)plan_workspace_edit(conflict, documents);
    } catch (const RpcFault& fault) { alias_overlap = fault.code == -32602; }
    assert(alias_overlap);

    auto version_documents = documents;
    auto version_input = input;
    version_documents["file:///a.cpp"]["version"] = -1;
    version_input["documentChanges"][1]["textDocument"]["version"] = -1;
    assert(plan_workspace_edit(version_input, version_documents)["documentChanges"][0]["textDocument"]["version"] == -1);
    const auto overflow_version = (std::numeric_limits<std::uint64_t>::max)();
    bool version_overflow_rejected = false;
    try {
        version_input["documentChanges"][1]["textDocument"]["version"] = overflow_version;
        (void)plan_workspace_edit(version_input, version_documents);
    } catch (const RpcFault& fault) { version_overflow_rejected = fault.code == -32602; }
    assert(version_overflow_rejected);
    bool document_overflow_rejected = false;
    try {
        version_documents["file:///a.cpp"]["version"] = overflow_version;
        version_input["documentChanges"][1]["textDocument"]["version"] = -1;
        (void)plan_workspace_edit(version_input, version_documents);
    } catch (const RpcFault& fault) { document_overflow_rejected = fault.code == -32602; }
    assert(document_overflow_rejected);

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
    auto annotated = input;
    annotated["changeAnnotations"] = {{"review", {{"label", "Review edit"}, {"needsConfirmation", true}}},
                                       {"rename", {{"label", "Review rename"}, {"needsConfirmation", true}}}};
    annotated["documentChanges"][1]["edits"][0]["annotationId"] = "review";
    annotated["documentChanges"].push_back({{"kind","rename"},{"oldUri","file:///a.cpp"},
        {"newUri","file:///c.cpp"},{"annotationId","rename"}});
    const auto annotated_plan = plan_workspace_edit(annotated, documents, {"file:///a.cpp"});
    assert(annotated_plan.at("changeAnnotations") == annotated.at("changeAnnotations"));
    assert(annotated_plan.at("documentChanges")[0]["edits"][1]["annotationId"] == "review");
    assert(!annotated_plan.at("documentChanges")[0]["edits"][0].contains("annotationId"));
    assert(annotated_plan.at("documentChanges")[2]["annotationId"] == "rename");
    bool absent_annotation = false;
    try {
        auto invalid = annotated;
        invalid["changeAnnotations"].erase("review");
        (void)plan_workspace_edit(invalid, documents, {"file:///a.cpp"});
    } catch (const RpcFault& fault) { absent_annotation = fault.code == -32602; }
    assert(absent_annotation);
    bool malformed_annotation = false;
    try {
        auto invalid = annotated;
        invalid["changeAnnotations"]["review"]["needsConfirmation"] = "yes";
        (void)plan_workspace_edit(invalid, documents, {"file:///a.cpp"});
    } catch (const RpcFault& fault) { malformed_annotation = fault.code == -32602; }
    assert(malformed_annotation);

}
