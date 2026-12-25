// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cassert>
#include <cstddef>
#include <iostream>
#include <vector>
using namespace cx::model;
struct ByteRecord {
    std::byte value{};
    static constexpr auto cx_fields() { return fields(field<&ByteRecord::value>("value").range(2,200)); }
};
int main() {
    auto bytes = validate_json<std::vector<std::byte>>("[0,255,128]");
    assert(bytes && bytes->size() == 3);
    assert((*bytes)[0] == std::byte{0} && (*bytes)[1] == std::byte{255} && (*bytes)[2] == std::byte{128});
    assert(dump_json(*bytes).value() == "[0,255,128]");
    for (auto invalid : {"-1", "256"}) {
        auto result = validate_json<std::byte>(invalid);
        assert(!result && result.error().errors[0].type == "int_range");
    }
    for (auto invalid : {"true", "1.0", "\"7\""}) {
        auto result = validate_json<std::byte>(invalid);
        assert(!result && result.error().errors[0].type == "int_type");
    }
    auto coerced = validate_json<std::byte>(R"("7")", {.types=typing::coerce});
    assert(coerced && *coerced == std::byte{7});
    auto typed = validate_json<ByteRecord>(R"({"value":2})");
    assert(typed && dump_json(*typed).value() == R"({"value":2})");
    auto too_high = validate_json<ByteRecord>(R"({"value":201})");
    assert(!too_high && too_high.error().errors[0].type == "less_than_equal");
    typed->value = std::byte{1};
    auto too_low = dump_json(*typed);
    assert(!too_low && too_low.error().errors[0].type == "greater_than_equal");
    auto nested = validate_json<std::vector<std::byte>>("[0,256]");
    assert(!nested && nested.error().errors[0].loc == location({std::size_t(1)}));
    auto schema_ = schema_json<std::byte>();
    assert(schema_.find("\"minimum\":0") != std::string::npos);
    assert(schema_.find("\"maximum\":255") != std::string::npos);
    auto record_schema = schema_json<ByteRecord>();
    assert(record_schema.find("\"minimum\":2") != std::string::npos);
    assert(record_schema.find("\"maximum\":200") != std::string::npos);
    std::cout << "PASS std::byte typed JSON octets, schema, coercion and range diagnostics\n";
}
