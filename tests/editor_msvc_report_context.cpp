// SPDX-License-Identifier: Apache-2.0
#include "editor_msvc_report_context.hpp"
#include <cassert>

// Source-only tests. All input and returned JSON values own their storage.
void test_editor_msvc_report_context() {
    using namespace cx;
    using cx::editor::msvc_report_native_toolchain_rows;

    Json compiler = {
        {"family", "msvc"}, {"executable", "C:/Tools/cl.exe"},
        {"directory", "C:/work/build"},
        {"arguments", Json::array({"cl.exe", "/DNAME=a b", "", "/I..", "../a.cpp", "/I.."})}
    };
    Json origin = {{"source", "a.cpp2"}, {"generated", "a.cpp"}};
    Json action = {
        {"target", "app"}, {"profile", "Debug"}, {"source", "a.cpp"},
        {"compiler", compiler}, {"cpp2Origin", origin}
    };
    Json build = {{"format", "cx-msvc-build/1"}, {"project", "demo"},
                  {"actions", Json::array({action})}};
    Json rows = msvc_report_native_toolchain_rows(build);
    build = Json();
    assert(rows.size() == 1);
    assert(rows.at(0).at("compiler").at("arguments") == compiler.at("arguments"));
    assert(rows.at(0).at("cpp2Origin") == origin);
    NativeToolchainContextKey key{"demo", "app", "Debug", "a.cpp"};
    auto selected = select_native_toolchain_context(rows, key);
    assert(selected.status == NativeToolchainSelectionStatus::selected);
    assert(selected.context && selected.context->cpp2_origin == origin);

    Json editor = {
        {"format", "cx-msvc-editor-project-context/1"}, {"project", "demo"},
        {"contexts", Json::array({
            Json{{"target", "app"}, {"configuration", "Debug"}, {"source", "a.cpp"},
                 {"compileContext", compiler}},
            Json{{"target", "app"}, {"configuration", "Release"}, {"source", "a.cpp"},
                 {"supported", false}, {"compileContext", compiler}}
        })}
    };
    rows = msvc_report_native_toolchain_rows(editor);
    assert(rows.size() == 1);
    assert(!rows.at(0).contains("cpp2Origin"));
    assert(rows.at(0).at("profile") == "Debug");
    editor["contexts"].push_back(editor.at("contexts").at(0));
    rows = msvc_report_native_toolchain_rows(editor);
    assert(select_native_toolchain_context(rows, key).status == NativeToolchainSelectionStatus::ambiguous);

    editor["contexts"] = Json::array({Json{{"target", "app"}, {"configuration", "Debug"},
        {"source", "a.cpp"}, {"compileContext", Json{{"argv", Json::array({"cl.exe", 42})},
        {"directory", "build"}, {"executable", "cl.exe"}}}}});
    assert(msvc_report_native_toolchain_rows(editor).empty());
    Json observed_context={{"format","cx-msvc-editor-project-context/1"},{"project","C:/project"},{"contexts",Json::array({
        Json{{"target","app"},{"configuration","Debug"},{"source","C:/project/a.cpp2"},{"supported",true},
            {"compileContext",{{"directory","C:/project"},{"argv",Json::array({"cl.exe","/std:c++latest","generated.cpp"})},
                               {"generatedSource","C:/project/generated.cpp"}}}}
    })}};
    Json actual_report={{"format","cx-msvc-check/1"},{"editorCompileContexts",observed_context}};
    auto actual_rows=msvc_report_native_toolchain_rows(actual_report);
    assert(actual_rows.size()==1 && actual_rows.at(0).at("compiler").at("executable")=="cl.exe");
    assert(actual_rows.at(0).at("cpp2Origin").at("generated")=="C:/project/generated.cpp");
    Json request={{"report",actual_report},{"identity",{{"project","C:/project"},{"target","app"},{"profile","Debug"},{"source","C:/project/a.cpp2"}}}};
    auto context_query=editor::native_toolchain_context_query(request);
    assert(context_query.at("status")=="selected" && context_query.at("compiler").at("family")=="msvc");
    request["identity"]["profile"]="Release";
    assert(editor::native_toolchain_context_query(request).at("status")=="notFound");
    assert(msvc_report_native_toolchain_rows(Json()).empty());
    assert(msvc_report_native_toolchain_rows(Json{{"format", "unknown"}}).empty());
}

int main() { test_editor_msvc_report_context(); }
