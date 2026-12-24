// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/core/csv.hpp"

#include <cassert>
#include <string>
#include <vector>

int main() {
    using namespace cx;
    CsvReader reader;
    assert(reader.feed("name,comment\r").has_value());
    assert(reader.feed("\nAda,\"hello,\r").has_value());
    assert(reader.feed("\nworld\"\r\nBob,\"say \"\"").has_value());
    assert(reader.feed("hi\"\r\n").has_value());
    auto parsed = reader.finish();
    assert(parsed.has_value());
    const std::vector<CsvRow> expected{{"name", "comment"}, {"Ada", "hello,\r\nworld"}, {"Bob", "say \"hi"}};
    assert(*parsed == expected);
    assert(csv_write(*parsed) == "name,comment\r\nAda,\"hello,\r\nworld\"\r\nBob,\"say \"\"hi\"\"");

    CsvReader bad;
    assert(bad.feed("a,\"b\"x").has_value() == false);
    assert(bad.feed("ignored").has_value() == false);

    CsvReader limited(CsvLimits{3, 2, 2});
    assert(limited.feed("a,b").has_value());
    assert(limited.finish().has_value());

    CsvReader column_limited(CsvLimits{100, 10, 1});
    auto too_many = column_limited.feed("a,b");
    assert(!too_many);
    assert(too_many.error().code == CsvErrorCode::column_limit);
}
