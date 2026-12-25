// SPDX-License-Identifier: Apache-2.0
#include "cps_tool_runtime_closure.hpp"
#include <cassert>
using namespace cx::cps;
using cx::Json;
using cx::string;
int main() {
    Usage usage;usage.tools={"compiler"};
    const std::vector<ResolvedToolIdentity> ids{{"compiler",{"SDK","compiler","Release","host-x64"}}};
    auto host=[](const string &path) {return Json{{"kind","host-runtime"},{"destination",path},{"component","compiler"}};};
    auto target=[](const string &path) {return Json{{"kind","runtime"},{"destination",path}};};
    auto manifest=[](Json files) {return Json{{"package","SDK"},{"configuration","Release"},{"files",std::move(files)}};};
    auto valid=manifest(Json::array({host("bin\\./shared.dll"),host("bin/shared.dll"),target("target/lib.so")}));
    auto result=tool_runtime_closure(usage,valid,ids);
    assert(result&&result->at("tools").at(0).at("files")==Json::array({"bin/shared.dll"}));
    assert(result->at("ambiguous").empty());
    valid["files"].push_back(target("bin\\shared.dll"));
    result=tool_runtime_closure(usage,valid,ids);
    assert(result&&result->at("tools").at(0).at("files").empty());
    assert(result->at("ambiguous").at(0).at("reason")=="target-runtime-collision");
    for (const string bad : {"bin/","bin/.","bin\\","bin\\.","bin/bad\nfile.dll","bin/bad\tfile.dll"}) {
        for (const auto &entry : {host(bad),target(bad)}) {
            auto malformed=manifest(Json::array({entry}));
            result=tool_runtime_closure(usage,malformed,ids);
            assert(!result && result.error().code=="invalid-install-manifest");
            assert(result.error().message==(bad.find_first_of("\n\t")!=string::npos ?
                "Invalid relative host runtime path." : "Host runtime path names no file."));
        }
    }
}
