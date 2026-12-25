// SPDX-License-Identifier: Apache-2.0
#include "sdk_profile_materials.hpp"
#include <cassert>
int main() {
    using cx::Json;
    using cx::sdk_profile_name;
    using cx::sdk_require_declared_materials;
    assert(sdk_profile_name({{"cxc", "0.1.0"}}, false) == "full");
    assert(sdk_profile_name({{"profile", "full"}, {"cxc", "0.1.0"}}, false) == "full");
    assert(sdk_profile_name({{"profile", "core"}, {"cxc", "0.1.0"}}, false) == "core");
    assert(sdk_profile_name(Json::object(), true) == "full");
    assert(sdk_profile_name({{"profile", "full"}}, true) == "full");
    auto rejects = [&](auto call, const char *message) {
        bool rejected = false;
        try { call(); }
        catch (const cx::internal::Failure &e) {
            assert(e.code == "sdk");
            assert(std::string(e.what()) == message);
            rejected = true;
        }
        assert(rejected);
    };
    rejects([&]{ (void)sdk_profile_name(Json::array(), false); }, "SDK descriptor must be an object");
    rejects([&]{ (void)sdk_profile_name({{"profile", 1}}, true); }, "SDK profile must be a string");
    rejects([&]{ (void)sdk_profile_name({{"profile", "unknown"}}, true); }, "unsupported SDK profile");
    rejects([&]{ (void)sdk_profile_name({{"profile", "core"}, {"cxc", "0.1.0"}}, true); }, "unsupported SDK profile");
    for (const auto &doc : {Json::object(), Json{{"cxc", nullptr}}, Json{{"cxc", 1}}, Json{{"cxc", ""}}})
        rejects([&]{ (void)sdk_profile_name(doc, false); }, "a complete CX SDK requires CXC and its built-in Cpp2 frontend");
    // Declaration-only fixture: values deliberately contain no file digests or bytes.
    const cx::Strings required{"bin/cx", "runtime.cppm"};
    Json files = {{"bin/cx", Json::object()}, {"runtime.cppm", Json::object()}, {"optional", Json::object()}};
    sdk_require_declared_materials(files, required);
    rejects([&]{ sdk_require_declared_materials(Json::array(), required); }, "SDK files must be an object");
    files.erase("runtime.cppm");
    rejects([&]{ sdk_require_declared_materials(files, required); }, "required component missing from manifest: runtime.cppm");
    files["runtime.cppm"] = "not a record";
    rejects([&]{ sdk_require_declared_materials(files, required); }, "invalid required component record: runtime.cppm");
}
