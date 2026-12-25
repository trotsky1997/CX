// SPDX-License-Identifier: Apache-2.0
#include "cps_component_tree.hpp"
#include <cassert>
using cx::Json;
using namespace cx::cps;

int main() {
    const Json root{{"package","App"},{"component","main"}};
    const Json debug{{"package","Math"},{"component","core"},{"configuration","Debug"}};
    const Json release{{"package","Math"},{"component","core"},{"configuration","Release"}};
    Json graph={{"nodes",Json::array({root,debug,release})},
                {"edges",Json::array({Json{{"from",root},{"to",release}},
                                      Json{{"from",root},{"to",debug}},
                                      Json{{"from",debug},{"to",release}}})},
                {"roots",Json::array({root})}};
    auto tree=component_tree_from_graph(graph);
    assert(tree && tree->roots.size()==1);
    const auto& children=tree->roots[0].children;
    assert(children.size()==2);
    assert(children[0].id=="Math:core@Debug" && children[0].configuration=="Debug" && !children[0].repeated);
    assert(children[0].children.size()==1 && !children[0].children[0].repeated);
    assert(children[0].children[0].id=="Math:core@Release");
    assert(children[1].id=="Math:core@Release" && children[1].configuration=="Release" && children[1].repeated);
    auto rendered=component_tree_json(*tree);
    assert(rendered["roots"][0]["children"][0]["configuration"]=="Debug");

    // An unqualified reference does not select either configured node by accident.
    auto ambiguous=graph;
    ambiguous["roots"]=Json::array({Json{{"package","Math"},{"component","core"}}});
    tree=component_tree_from_graph(ambiguous);
    assert(tree && tree->roots[0].id=="Math:core" && tree->roots[0].missing);
    auto duplicate=graph;
    duplicate["nodes"].push_back(debug);
    tree=component_tree_from_graph(duplicate);
    assert(!tree && tree.error().code=="cps-component-tree" &&
           tree.error().message=="duplicate graph node: Math:core@Debug");

    // Explicit IDs remain the graph's authoritative coordinates, even
    // if configuration metadata is present and two package names coincide.
    auto explicit_id=debug;
    explicit_id["id"]=3;
    auto explicit_release=release;
    explicit_release["id"]="release-key";
    graph={{"nodes",Json::array({explicit_id,explicit_release})},
           {"edges",Json::array({Json{{"from",3},{"to","release-key"}}})},
           {"roots",Json::array({3})}};
    tree=component_tree_from_graph(graph);
    assert(tree && tree->roots[0].id=="3" && tree->roots[0].configuration=="Debug");
    assert(tree->roots[0].children[0].id=="release-key" &&
           tree->roots[0].children[0].configuration=="Release");
}
