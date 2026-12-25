// SPDX-License-Identifier: Apache-2.0

#include <cassert>
#include <string>
#include <vector>

#include <iostream>
#ifdef CX_CORE_MODULE_SIDE
import cx.core;
#else
#include <cx/core.hpp>
#endif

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
    const auto encoded=csv_write(*parsed);
    assert(encoded == "name,comment\r\nAda,\"hello,\r\nworld\"\r\nBob,\"say \"\"hi\"");
    CsvReader reparse;
    assert(reparse.feed(encoded));
    assert(reparse.finish().value()==expected);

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
    // Actual chunk ownership and RFC 4180 quoted independent CR/LF.
    CsvReader split;
    std::string chunk="\"A\r";
    assert(split.feed(chunk));
    chunk.assign("B\nC\",\"\"\r");
    assert(split.feed(chunk));
    chunk.assign("\n");
    assert(split.feed(chunk));
    chunk.clear();
    auto rows=split.finish();
    assert(rows && *rows==std::vector<CsvRow>({{"A\rB\nC",""}}));
    CsvReader single;
    assert(single.feed(csv_write(std::vector<CsvRow>{{""}})));
    auto roundtrip=single.finish();
    assert(roundtrip && *roundtrip==std::vector<CsvRow>({{""}}));
    CsvReader one_row(CsvLimits{10,1,2});
    assert(one_row.feed("a,b\r\n"));
    auto one=one_row.finish();
    assert(one && one->size()==1);
    CsvReader sticky;
    auto first=sticky.feed("a,\"b\"x");
    assert(!first && first.error().code==CsvErrorCode::data_after_quote);
    auto repeated=sticky.feed("ignored");
    auto ended=sticky.finish();
    assert(!repeated && !ended && repeated.error()==first.error() && ended.error()==first.error());
    std::cout<<"instrumentation: chunk ownership, quoted bare CR/LF, exact terminated row and sticky first error\n";
}
