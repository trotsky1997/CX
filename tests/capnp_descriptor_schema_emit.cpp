// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_descriptor_schema_emit.hpp>

#include <cassert>
#include <string>
#include <vector>

int main() {
    using namespace cx::model::capnp::schema;

    std::vector<DescriptorField> fields{
        {"count", 0, "UInt32", std::string("7"), {}, {}},
        {"label", 1, "Text", {}, {}, {}},
        {"items", 2, "List", {}, {}, {Type{"UInt16", {}}}},
        {"custom", 3, "UInt64", {}, std::string("Counter"), {}}
    };

    auto result = emit_descriptor_schema("Example", 0xabcdef0123456789ULL, fields);
    assert(result);
    assert(result->find("struct Example") != std::string::npos);
    assert(result->find("count @0 :UInt32 = 7") != std::string::npos);
    assert(result->find("label @1 :Text") != std::string::npos);
    assert(result->find("items @2 :List(UInt16)") != std::string::npos);
    assert(result->find("custom @3 :Counter") != std::string::npos);

    // Invalid entries are accumulated as field-local errors in one result.
    std::vector<DescriptorField> invalid{
        {"first", 0, "", {}, {}, {}},
        {"second", 1, "Text", {}, std::string("bad-name"), {}}
    };
    auto rejected = emit_descriptor_schema("Example", 0xabcdef0123456789ULL, invalid);
    assert(!rejected);
    assert(rejected.error().errors.size() == 2);
    return 0;
}
