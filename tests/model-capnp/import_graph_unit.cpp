// SPDX-License-Identifier: Apache-2.0
#include "../../support/cx/model/capnp_import_graph.hpp"

#include <cassert>
#include <string>
#include <unordered_map>

using namespace cx::model::capnp::schema;

int main() {
    const std::string root =
        "@0x1;\nusing First = import \"one.capnp\";\n"
        "using Again = import \"./one.capnp\";\n";
    const std::string child = "@0x2;\nstruct Child { value @0 :UInt32; }\n";
    unsigned loads = 0;
    ImportSourceLoader loader = [&](std::string_view key, std::string_view containing)
        -> std::expected<ImportSource, Error> {
        ++loads;
        assert(containing == "root.capnp");
        if (key == "one.capnp") return ImportSource{"lib/one.capnp", child};
        if (key == "./one.capnp") return ImportSource{"lib/one.capnp", "ignored"};
        return std::unexpected(Error{{}, "missing test import"});
    };

    auto graph = parse_import_graph("root.capnp", root, loader);
    assert(graph);
    assert(graph->nodes.size() == 2);
    assert(loads == 2);
    assert(graph->resolve_alias("root.capnp", "First")->identity == "lib/one.capnp");
    assert(graph->resolve_alias("root.capnp", "Again")->source == child);

    const std::string cycle_root = "@0x3;\nusing Loop = import \"back.capnp\";\n";
    const std::string cycle_child = "@0x4;\nusing Back = import \"root.capnp\";\n";
    ImportSourceLoader cycle_loader = [&](std::string_view, std::string_view containing)
        -> std::expected<ImportSource, Error> {
        if (containing == "root") return ImportSource{"child", cycle_child};
        return ImportSource{"root", cycle_root};
    };
    auto cycle = parse_import_graph("root", cycle_root, cycle_loader);
    assert(!cycle);
    assert(cycle.error().message == "cyclic import detected");

    ImportGraphLimits limited;
    limited.max_files = 1;
    auto over_limit = parse_import_graph("root.capnp", root, loader, limited);
    assert(!over_limit);
    assert(over_limit.error().message == "import graph file limit exceeded");
}
