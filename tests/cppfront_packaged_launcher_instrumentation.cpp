// SPDX-License-Identifier: Apache-2.0
#include "cppfront.hpp"
#include <iostream>
#include <cassert>
int main(int argc, char **argv) {
    using namespace cx;
    assert(argc == 2);
    const auto root = fs::canonical(path(argv[1]));
    const auto inner = root / "sdk/usr/lib/cx/lib/cxc";
    for (auto selected : {inner / "bin/cxc", root / "bin/cxc"}) {
        Cppfront frontend(selected);
        const auto result = frontend.inspect(root, Json::object(), true);
        assert(result.at("executed").get<bool>());
        assert(result.at("language") == cpp2_language);
        assert(result.at("version").get<string>().starts_with("cppfront compiler "));
        assert(result.at("cxcDriver") == u8(inner / "bin/cxc"));
        assert(result.contains("cxcLauncher") == (selected == root / "bin/cxc"));
        std::cout << Json{{"selected", u8(selected)}, {"driver", result.at("cxcDriver")},
          {"frontend", result.at("path")}, {"version", result.at("version")},
          {"language", result.at("language")}, {"executed", result.at("executed")}}.dump() << "\n";
    }
}
