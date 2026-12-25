// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_model.hpp>
#include <cassert>
#include <iostream>
#include <string>
#ifdef CX_CAPNP_PUBLIC_GENERATED_MODULE
import cx.test.model;
#else
import cx.test.model.bound;
#endif

int main() {
    namespace m = cx::test::model;
    namespace cp = cx::model::capnp;
    assert(m::Entry::cx_file_id == 0xabcdef1234567801ULL);
    assert(m::Entry::cx_field_metadata[0].ordinal == 0 && !m::Entry::cx_field_metadata[0].pointer);
    assert(m::Entry::cx_field_metadata[1].ordinal == 1 && m::Entry::cx_field_metadata[1].pointer);
    assert(m::Entry::cx_field_metadata[2].ordinal == 2 && m::Entry::cx_field_metadata[2].slot == 1);
    std::size_t bytes = 0;
    auto survivor = [&] {
        m::Entry original{47, "generated-module", {3, 5, 8}};
        auto encoded = cp::encode_model(original);
        assert(encoded);
        bytes = encoded->size();
        auto reader = cp::Reader::parse(*encoded);
        assert(reader);
        auto root = reader->root().as_struct();
        assert(root && root->scalar<std::uint32_t>(0).value() == 47 &&
               root->pointer(0).text().value() == "generated-module");
        auto list = root->pointer(1).as_list();
        assert(list && list->size() == 3 && list->scalar<std::uint16_t>(2).value() == 8);
        auto decoded = cp::decode_model<m::Entry>(encoded->bytes());
        assert(decoded && decoded->amount == 47 && decoded->values.size() == 3);
        return std::move(*decoded);
    }();
    assert(survivor.title == "generated-module" && survivor.values[2] == 8 && survivor.amount == 47);
    std::cout << "bound_wire_bytes=" << bytes << " wire_amount=" << survivor.amount
              << " wire_list_count=" << survivor.values.size() << " wire_last_value=" << survivor.values[2]
              << " imported_descriptor_rows=3 owning_after_frame=1\n";
}
