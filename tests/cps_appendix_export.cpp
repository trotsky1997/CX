// SPDX-License-Identifier: Apache-2.0
#include "cps_appendix_export.hpp"

#include <cassert>

using cx::Json;
using cx::Path;

int main() {
    Json description = {
        {"name", "Foo"}, {"prefix", std::filesystem::absolute("foo-install").generic_string()},
        {"version", "1.2.0"}, {"default_components", Json::array({"core"})},
        {"components", {
            {"core", {{"type", "archive"}, {"location", "lib/libfoo.a"},
                {"configurations", {
                    {"Debug", {{"location", "lib/debug/libfoo.a"}, {"compile_flags", Json::array({"-g"})}}},
                    {"Release", {{"location", "lib/release/libfoo.a"}}}
                }}}}
        }}
    };

    auto exported = cx::cps::export_split_documents(description);
    assert(exported);
    assert(exported->size() == 3);
    assert(exported->contains("Foo.cps"));
    assert(exported->contains("Foo@Debug.cps"));
    assert(exported->contains("Foo@Release.cps"));

    const Json& base = exported->at("Foo.cps");
    assert(base["components"]["core"]["type"] == "archive");
    assert(base["components"]["core"]["location"] == "lib/libfoo.a");
    assert(!base["components"]["core"].contains("configurations"));
    assert(exported->at("Foo@Debug.cps").size() == 3);
    assert(!exported->at("Foo@Debug.cps")["components"]["core"].contains("type"));

    std::vector<std::pair<Path, Json>> supplements{
        {"Foo@Debug.cps", exported->at("Foo@Debug.cps")},
        {"Foo@Release.cps", exported->at("Foo@Release.cps")}
    };
    auto merged = cx::cps::merge_documents(base, supplements);
    assert(merged);
    assert((*merged)["components"]["core"]["type"] == "archive");
    assert((*merged)["components"]["core"]["configurations"]["Debug"]["location"] == "lib/debug/libfoo.a");
    assert((*merged)["components"]["core"]["configurations"]["Debug"]["compile_flags"][0] == "-g");
    assert((*merged)["components"]["core"]["configurations"]["Release"]["location"] == "lib/release/libfoo.a");

    const Json extra={{"name","Foo"},{"components",{{"extra",{{"type","interface"}}}}}};
    const Json configured={{"name","Foo"},{"configuration","Debug"},{"components",{{"extra",{{"compile_flags",Json::array({"-g"})}}}}}};
    auto combined=cx::cps::merge_documents(base,{{"Foo-extra.cps",extra},{"Foo-extra@debug.cps",configured}});
    assert(combined);
    assert(combined->at("components").at("extra").at("configurations").at("Debug").at("compile_flags")[0]=="-g");
    auto invalid_config=configured;
    invalid_config["configuration"]=Json::object();
    assert(!cx::cps::merge_documents(base,{{"Foo-extra.cps",extra},{"Foo-extra@debug.cps",invalid_config}}));
    Json invalid = description;
    invalid["name"] = "Foo/Bar";
    assert(!cx::cps::export_split_documents(invalid));
}
