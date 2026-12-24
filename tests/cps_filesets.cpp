// SPDX-License-Identifier: Apache-2.0
#include "cps_filesets.hpp"

#include <cassert>
#include <string>

using namespace cx;
using namespace cx::cps;

int main() {
    Package package;
    package.descriptor = Path("/tmp/pkg/cps.json");
    Json component = Json::object({
        {"file_sets", Json::array({
            Json::object({{"type", "includes"}, {"root", "include"},
                          {"files", Json::array({"api/core.hpp", "api/detail.hpp"})}}),
            Json::object({{"type", "includes"}, {"root", "generated"},
                          {"files", Json::array({"version.hpp"})}}),
            Json::object({{"type", "embeds"}, {"root", "resources"},
                          {"files", Json::array({"data.bin"})}})
        })}
    });

    auto expanded = expand_file_sets(package, component);
    assert(expanded);
    assert(expanded->size() == 4);
    assert((*expanded)[0].type == "includes");
    assert((*expanded)[0].logical == "include/api/core.hpp");
    assert((*expanded)[0].resolved == Path("/tmp/pkg/include/api/core.hpp"));
    assert((*expanded)[1].logical == "include/api/detail.hpp");
    assert((*expanded)[2].type == "includes"); // Multiple declarations of one type survive.
    assert((*expanded)[2].logical == "generated/version.hpp");
    assert((*expanded)[3].type == "embeds");
    assert((*expanded)[3].logical == "resources/data.bin");

    component["file_sets"][0]["files"] = Json::array({"../outside.hpp"});
    auto traversal = expand_file_sets(package, component);
    assert(!traversal);
    assert(traversal.error().code == "unsafe_file_set_path");

    component["file_sets"] = Json::array({Json::object({
        {"type", "sources"}, {"root", "src"}, {"files", Json::array({"main.cpp"})}
    })});
    auto unsupported = expand_file_sets(package, component);
    assert(!unsupported);
    assert(unsupported.error().code == "unsupported_file_set_type");
}
