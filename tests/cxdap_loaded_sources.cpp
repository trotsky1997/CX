// SPDX-License-Identifier: Apache-2.0
#include "../src/cxdap_loaded_sources.hpp"
#include <cassert>
#include <stdexcept>
#include <utility>

using namespace cx::debug;
using cx::string;

namespace {
MaterialLine line_at(const string& path) {
    MaterialLine line;
    line.source = path;
    line.line = 1;
    return line;
}

template<class F> void rejects(F operation) {
    bool rejected = false;
    try { operation(); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
}
}

int main() {
    DebugMaterials material;
    material.lines = {line_at("/build/project/src/main.cpp"),
        line_at("/build/project/src/main.cpp"),
        line_at("/build/project/src/empty.cpp"),
        line_at("/build/project/src2/missing.cpp"),
        line_at("/build/project/src/../secret.cpp"),
        line_at("/unselected/private.cpp"), line_at("")};
    const std::vector<DapSourceFile> files = {
        {"src/main.cpp", string("int main() {}"), "text/x-c++src"},
        {"src/empty.cpp", string{}, ""},
        {"src/plain.cpp", std::nullopt, ""}};
    const std::vector<DapSourceMap> maps = {{"/build/project/src", "src"}};
    DapLoadedSources sources(material, "/workspace", files, maps);
    const auto body = sources.loaded_sources_body();
    assert(body.at("sources").size() == 6);
    const auto main = sources.source_for_path("/build/project/src/main.cpp");
    assert(main && main->at("path") == "/workspace/src/main.cpp");
    const auto main_ref = main->at("sourceReference").get<std::int64_t>();
    assert(main_ref > 0);
    const auto content = sources.source_body(main_ref);
    assert(content && content->at("content") == "int main() {}");
    assert(content->at("mimeType") == "text/x-c++src");
    const auto empty = sources.source_for_path("/build/project/src/empty.cpp");
    assert(empty);
    const auto empty_body = sources.source_body(empty->at("sourceReference").get<std::int64_t>());
    assert(empty_body && empty_body->at("content") == "");
    assert(!empty_body->contains("mimeType"));
    for (const auto* path : {"/build/project/src2/missing.cpp",
             "/build/project/src/../secret.cpp", "/unselected/private.cpp"}) {
        const auto source = sources.source_for_path(path);
        assert(source && source->at("adapterData").at("recordedPath") == path);
        assert(!source->contains("path") && !source->contains("sourceReference"));
    }
    assert(!sources.source_for_path(""));
    assert(!sources.source_body(0) && !sources.source_body(-1));
    assert(!sources.source_body(9999));

    // Return an owning object, not a dependent conversion of the map entry.
    // Missing/invalid references and unrecorded paths remain disengaged.
    assert(!sources.source_for_path("/build/project/src/absent.cpp"));
    assert(main->is_object() && content->is_object() && empty_body->is_object());
    auto body_copy = sources.source_body(main_ref);
    auto source_copy = sources.source_for_path("/build/project/src/main.cpp");
    assert(body_copy && source_copy);
    (*body_copy)["content"] = nullptr;
    (*source_copy)["path"] = nullptr;
    assert(body_copy->at("content").is_null());
    assert(source_copy->at("path").is_null());
    assert(sources.source_body(main_ref)->at("content") == "int main() {}");
    assert(sources.source_for_path("/build/project/src/main.cpp")->at("path") == "/workspace/src/main.cpp");
    const auto detached = [&] {
        DapLoadedSources local(material, "/workspace", files, maps);
        const auto path = local.source_for_path("/build/project/src/main.cpp");
        const auto body = local.source_body(path->at("sourceReference").get<std::int64_t>());
        return std::pair{path, body};
    }();
    assert(detached.first && detached.first->at("path") == "/workspace/src/main.cpp");
    assert(detached.second && detached.second->at("content") == "int main() {}");

    // Longest component prefix wins, including Windows-style recorded paths.
    DebugMaterials windows;
    windows.lines = {line_at("C:\\build\\lib\\a.cpp"),
                     line_at("C:/build/lib/a.cpp"), line_at("C:/build/library/a.cpp")};
    DapLoadedSources mapped(windows, "D:/selected", {{"special/a.cpp", {}, ""}},
        {{"C:/build", "general"}, {"C:/build/lib", "special"}});
    const auto a = mapped.source_for_path("C:\\build\\lib\\a.cpp");
    const auto b = mapped.source_for_path("C:/build/lib/a.cpp");
    assert(a && b && *a == *b);
    assert(a->at("path") == "D:/selected/special/a.cpp");
    assert(!a->contains("sourceReference"));
    const auto library = mapped.source_for_path("C:/build/library/a.cpp");
    assert(library && library->at("path")=="D:/selected/general/library/a.cpp" && !library->contains("sourceReference"));
    assert(mapped.loaded_sources_body().at("sources").size() == 2);

    // Explicit registrations remain available without line records.
    DapLoadedSources registered(DebugMaterials{}, "/workspace", {{"virtual.cpp", string("hello"), ""}});
    assert(registered.loaded_sources_body().at("sources").size() == 1);
    const auto virtual_ref = registered.loaded_sources_body().at("sources").at(0)
        .at("sourceReference").get<std::int64_t>();
    assert(registered.source_body(virtual_ref)->at("content") == "hello");
    const auto local_identity=sources.resolve_request({{"path","/workspace/src/main.cpp"}});
    assert(local_identity && local_identity.recorded_paths==std::vector<string>{"/build/project/src/main.cpp"});
    assert(sources.resolve_request({{"sourceReference",main_ref}}).recorded_paths==local_identity.recorded_paths);
    assert(!sources.resolve_request({{"path","/workspace/src/empty.cpp"},{"sourceReference",main_ref}}));
    assert(!sources.resolve_request({{"sourceReference",99999}}));
    assert(!sources.resolve_request({{"path","/workspace/../outside.cpp"}}));
    DapLoadedSources map_only(material,"/workspace",{},maps);
    const auto mapped_only=map_only.source_for_path("/build/project/src/main.cpp");
    assert(mapped_only && mapped_only->at("path")=="/workspace/src/main.cpp" && !mapped_only->contains("sourceReference"));
    assert(!map_only.has_content() && !map_only.source_body(1));
    assert(map_only.resolve_request({{"path","/workspace/src/main.cpp"}}));

    rejects([&] { DapLoadedSources x(material, "relative", files); });
    rejects([&] { DapLoadedSources x(material, "/workspace", {{"../secret", {}, ""}}); });
    rejects([&] { DapLoadedSources x(material, "/workspace", {{"/workspace2/file", {}, ""}}); });
    rejects([&] { DapLoadedSources x(material, "/workspace", {{"//server/file", {}, ""}}); });
    rejects([&] { DapLoadedSources x(material, "/workspace", {{"a", {}, ""}, {"./a", {}, ""}}); });
    rejects([&] { DapLoadedSources x(material, "/workspace", files, {{"/build", "../escape"}}); });
    rejects([&] { DapLoadedSources x(material, "/workspace", files, {{"/build", "src"}, {"/build/", "src"}}); });
    return 0;
}
