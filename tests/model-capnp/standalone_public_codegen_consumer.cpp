// SPDX-License-Identifier: Apache-2.0
#include "generated_standalone.hpp"
#include <cassert>
#include <iostream>
#include <string>

int main() {
    auto result = [] {
        std::string source = "ordinary owning";
        example::Record model{31, source, {3,5,8},example::Shade::blue};
        assert(model.title == source);
        return model;
    }();
    assert(result.count==31 && result.title=="ordinary owning" &&
           result.values.size()==3 && result.values[2]==8 && result.shade==example::Shade::blue);
    assert(example::Record_count_metadata.ordinal==0 && example::Record_title_metadata.ordinal==1 &&
           example::Record_values_metadata.ordinal==2 && example::Record_shade_metadata.ordinal==3);
    assert(example::Shade_red_metadata.ordinal==0 && example::Shade_blue_metadata.ordinal==1);
    assert(example::Record_metadata.file_id==0xded1c0decafef00dULL);
    std::cout << "standalone_count=" << result.count << " list_items=" << result.values.size()
              << " enum_ordinal=" << static_cast<unsigned>(result.shade)
              << " metadata_ordinals=6 owning_after_source=1\n";
}
