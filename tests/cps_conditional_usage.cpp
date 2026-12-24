// SPDX-License-Identifier: Apache-2.0
#include "cps_conditional_usage.hpp"
#include <algorithm>
#include <cassert>
using namespace cx;
using namespace cx::cps;
int main() {
    Package package;
    package.name="Demo"; package.version="1.0"; package.cps_version="0.15"; package.version_schema="simple";
    package.prefix=fs::absolute(path("conditional-install")).lexically_normal();
    package.descriptor=package.prefix/"Demo.cps"; package.configurations={"Debug","Release"};
    package.default_components={"core"};
    package.components=Json::parse(R"({
      "core":{"type":"interface","definitions":{"*":{"BASE":null,"MODE":"base"}},
        "x_cx_conditional_usage":[
          {"when":{"configuration":"Debug","language":"cpp","platform":{"kernel":"windows","isa":"x86_64"}},
           "usage":{"definitions":{"*":{"MODE":"windows"}},"compile_flags":{"cpp":["/WX"]},
                    "compile_requires":[":windows@@"]}},
          {"when":{"platform":{"kernel":"linux"}},
           "usage":{"compile_requires":[":linux@@"],"compile_flags":["-DLINUX"]}}
        ]},
      "windows":{"type":"interface","includes":["@prefix@/win"]},
      "linux":{"type":"interface","includes":["@prefix@/linux"]}
    })");
    ResolveOptions options; options.preferences={"Debug"}; options.language="cpp";
    options.target={{"kernel","windows"},{"isa","AMD64"}};
    auto windows=resolve({package},{"Demo:core"},options); assert(windows);
    assert(windows->selected.size()==2);
    assert(windows->usage.compile_flags==Strings{"/WX"});
    assert(std::find(windows->usage.definitions.begin(),windows->usage.definitions.end(),"MODE=windows")!=windows->usage.definitions.end());
    assert(windows->usage.includes==Strings{u8(package.prefix/"win")});
    assert(windows->selected[0].at("attributes").at("x_cx_conditional_matches")==Json::array({0}));
    assert(!windows->selected[0].at("attributes").contains("x_cx_conditional_usage"));
    auto linux_package=package;
    linux_package.components.erase("windows"); // An unselected dependency is never resolved.
    options.target={{"kernel","linux"},{"isa","aarch64"}};
    auto linux=resolve({linux_package},{"Demo:core"},options); assert(linux);
    assert(linux->selected.size()==2 && linux->usage.compile_flags==Strings{"-DLINUX"});
    assert(linux->usage.includes==Strings{u8(package.prefix/"linux")});
    options.target={{"kernel","windows"},{"isa","x86_64"}};
    options.preferences={"Release"};
    auto release=resolve({package},{"Demo:core"},options); assert(release);
    assert(release->selected.size()==1 && release->usage.compile_flags.empty());
    auto invalid=package;
    invalid.components["core"]["x_cx_conditional_usage"][0]["usage"]["shell"]="do not execute";
    auto rejected=resolve({invalid},{"Demo:core"},options);
    assert(!rejected && rejected.error().code=="cps-conditional" && rejected.error().source==package.descriptor);
    invalid=package;
    invalid.components["core"]["x_cx_conditional_usage"][0]["when"]["expression"]="host()";
    assert(!resolve({invalid},{"Demo:core"},options));
}
