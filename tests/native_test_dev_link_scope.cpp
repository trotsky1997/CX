// SPDX-License-Identifier: Apache-2.0
#include "../src/native_test_dev_link_scope.hpp"
#include <cassert>

using namespace cx;
int main() {
    Plan source{};
    auto add = [&](const string& id, const string& kind, bool host = false) {
        Node node{};
        node.id = id;
        node.is_host = host;
        node.cfg["native"] = {{"kind",kind}};
        return source.nodes.emplace(id,std::move(node)).first;
    };
    auto test = add("test","test");
    test->second.deps = {"regular"};
    test->second.dev_deps = {"fixture"};
    test->second.cfg["native"]["linkOrder"] = {"fixture","regular"};
    auto app = add("app","app");
    app->second.deps = {"regular"};
    app->second.dev_deps = {"fixture"};
    auto library = add("regular","static");
    library->second.dev_deps = {"nested-dev"};
    add("fixture","static");
    add("nested-dev","static");
    auto host = add("host-test","test",true);
    host->second.dev_deps = {"fixture"};
    auto unselected = add("unselected-test","test");
    unselected->second.dev_deps = {"fixture"};
    source.roots = {"test","app","host-test"};
    auto execution = source;
    native_test_dev_link_scope(execution);
    const auto& root = execution.nodes.at("test");
    assert((root.deps == Strings{"regular","fixture"}));
    assert(root.dev_deps.empty());
    assert(root.cfg["native"]["linkOrder"] == Json::array({"fixture","regular"}));
    assert((source.nodes.at("test").deps == Strings{"regular"}));
    assert((source.nodes.at("test").dev_deps == Strings{"fixture"}));
    assert((execution.nodes.at("app").deps == Strings{"regular"}));
    assert((execution.nodes.at("app").dev_deps == Strings{"fixture"}));
    assert(execution.nodes.at("regular").deps.empty());
    assert((execution.nodes.at("regular").dev_deps == Strings{"nested-dev"}));
    assert(execution.nodes.at("host-test").deps.empty());
    assert(execution.nodes.at("unselected-test").deps.empty());
    // Reprojection cannot duplicate direct operands.
    native_test_dev_link_scope(execution);
    assert((execution.nodes.at("test").deps == Strings{"regular","fixture"}));
}
