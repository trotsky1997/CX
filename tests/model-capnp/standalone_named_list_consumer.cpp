// SPDX-License-Identifier: Apache-2.0
#include "standalone_named_lists.hpp"
#include <cassert>
#include <iostream>
int main() {
    auto result = [] {
        example::Parent model{{example::Shade::red,example::Shade::blue}, {{{7},{11}},{{19}}}};
        return model;
    }();
    assert(result.shades.size()==2 && result.shades[1]==example::Shade::blue &&
           result.groups.size()==2 && result.groups[0].size()==2 && result.groups[1][0].value==19);
    assert(example::Parent_shades_metadata.ordinal==0 && example::Parent_groups_metadata.ordinal==1);
    std::cout << "enum_items=" << result.shades.size() << " nested_lists=" << result.groups.size()
              << " nested_values=3 last_value=" << result.groups[1][0].value << " owning=1\n";
}
