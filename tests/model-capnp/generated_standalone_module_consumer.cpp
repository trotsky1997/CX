// SPDX-License-Identifier: Apache-2.0
#include <cassert>
#include <iostream>
#include <string>
#ifdef CX_CAPNP_PUBLIC_GENERATED_MODULE
import cx.test.model;
#else
import cx.test.model.standalone;
#endif

int main() {
    namespace m = cx::test::model;
    auto owned = [] {
        std::string title = "generated-module";
        m::Entry entry{47, title, {3, 5, 8}};
        assert(entry.amount == 47 && entry.title == title && entry.values.size() == 3);
        return entry;
    }();
    assert(owned.title == "generated-module" && owned.values[2] == 8);
    assert(m::Entry_amount_metadata.ordinal == 0 && m::Entry_title_metadata.ordinal == 1 &&
           m::Entry_values_metadata.ordinal == 2);
    assert(m::Entry_metadata.file_id == 0xabcdef1234567801ULL &&
           std::string(m::Entry_values_metadata.name) == "Entry.values");
    std::cout << "standalone_amount=" << owned.amount << " list_size=" << owned.values.size()
              << " last_value=" << owned.values[2] << " imported_metadata_ordinals=3 owning=1\n";
}
