// SPDX-License-Identifier: Apache-2.0
#include "cppfront.hpp"
#include <cassert>
int main(int argc, char **argv) {
    using namespace cx;
    assert(argc == 2);
    const auto root = fs::canonical(path(argv[1]));
    const auto inner = root / "sdk/usr/lib/cx/lib/cxc";
    const auto direct = Cppfront(inner / "bin/cxc").inspect(root, Json::object(), false);
    assert(direct.at("cxcRoot") == u8(inner));
    assert(direct.at("cxcDriver") == u8(inner / "bin/cxc"));
    assert(!direct.contains("cxcLauncher"));
    const auto packaged = Cppfront(root / "bin/cxc").inspect(root, Json::object(), false);
    assert(packaged.at("cxcRoot") == direct.at("cxcRoot"));
    assert(packaged.at("cxcDriver") == direct.at("cxcDriver"));
    assert(packaged.at("path") == direct.at("path"));
    assert(packaged.at("include") == direct.at("include"));
    assert(packaged.at("cxcLauncher") == u8(root / "bin/cxc"));
    assert(packaged.at("cxSdkManifest") == u8(root / "toolchain.json"));
    assert(!packaged.at("executed").get<bool>());
    assert(!direct.at("executed").get<bool>());
}
