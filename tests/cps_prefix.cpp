// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <cassert>
#include <filesystem>
#include <string>

using namespace cx::cps;
namespace fs = std::filesystem;

int main() {
    const Path descriptor = Path("/opt/sdk/lib/cps/demo/demo.cps");

    Json absolute = Json::object();
    absolute["prefix"] = "/opt/sdk";
    auto fixed = package_prefix(descriptor, absolute);
    assert(fixed && fs::path(*fixed) == fs::path("/opt/sdk"));

    Json relocatable = Json::object();
    relocatable["cps_path"] = "@prefix@/lib/cps";
    auto deduced = package_prefix(descriptor, relocatable);
    assert(deduced && fs::path(*deduced) == fs::path("/opt/sdk"));

    Json mismatch = Json::object();
    mismatch["cps_path"] = "@prefix@/share/cps";
    auto bad = package_prefix(descriptor, mismatch);
    assert(!bad && bad.error().code == "prefix-mismatch");

    Package package;
    package.descriptor = descriptor;
    package.prefix = Path("/opt/sdk");
    auto prefixed = expand_path(package, "@prefix@/include/../include/demo");
    assert(prefixed && fs::path(*prefixed) == fs::path("/opt/sdk/include/demo"));

    auto relative = expand_path(package, "../share/demo/data.json");
    assert(relative && fs::path(*relative) == fs::path("/opt/sdk/lib/cps/demo/../share/demo/data.json").lexically_normal());

    auto embedded = expand_path(package, "assets/@prefix@/data");
    assert(embedded && fs::path(*embedded) == fs::path("/opt/sdk/lib/cps/demo/assets/@prefix@/data"));

    auto escape = expand_path(package, "@prefix@/../../outside");
    assert(!escape && escape.error().code == "invalid-path");
}
