// SPDX-License-Identifier: Apache-2.0

#include "cx/http/headers.hpp"

#include <cassert>
#include <string>
#include <string_view>
#include <vector>

namespace {

using cx::http::HeaderError;
using cx::http::HeaderOptions;
using cx::http::Headers;

void test_case_insensitive_lookups_and_ordered_values() {
    Headers headers;
    assert(headers.append("X-Trace", "first"));
    assert(headers.append("content-type", "text/plain"));
    assert(headers.append("x-TRACE", "second"));
    assert(headers.append("X-Trace", "third"));

    const auto first = headers.first("x-trace");
    assert(first && *first == "first");

    const auto values = headers.all("X-TRACE");
    assert((values == std::vector<std::string_view>{"first", "second", "third"}));
    assert(headers.all("missing").empty());
    assert(!headers.first("missing"));

    const auto entries = headers.entries();
    assert(entries.size() == 4);
    assert(entries[0].name == "X-Trace");
    assert(entries[0].value == "first");
    assert(entries[1].name == "content-type");
    assert(entries[2].value == "second");
    assert(entries[3].value == "third");
}

void test_append_set_erase_and_empty_values() {
    Headers headers;
    assert(headers.append("X-Mode", "old"));
    assert(headers.append("x-mode", "older"));
    assert(headers.append("X-Other", "keep"));

    assert(headers.set("x-MODE", "new"));
    assert(headers.size() == 2);
    const auto mode_values = headers.all("X-Mode");
    assert((mode_values == std::vector<std::string_view>{"new"}));
    assert(headers.first("x-mode") && *headers.first("x-mode") == "new");
    assert(headers.first("x-other") && *headers.first("x-other") == "keep");

    assert(headers.append("X-Empty", ""));
    const auto empty = headers.first("x-empty");
    assert(empty && empty->empty());
    const auto empty_values = headers.all("X-EMPTY");
    assert(empty_values.size() == 1 && empty_values.front().empty());

    headers.erase("X-MODE");
    assert(!headers.first("x-mode"));
    assert(headers.size() == 2);
    headers.erase("not-present");
    assert(headers.size() == 2);
}

void test_invalid_names_and_values() {
    Headers headers;

    const auto empty_name = headers.append("", "value");
    assert(!empty_name && empty_name.error() == HeaderError::invalid_name);
    const auto whitespace_name = headers.append("Bad Name", "value");
    assert(!whitespace_name && whitespace_name.error() == HeaderError::invalid_name);
    const auto control_name = headers.append(std::string_view("Bad\x01Name", 8), "value");
    assert(!control_name && control_name.error() == HeaderError::invalid_name);

    const auto carriage_return = headers.append("X-Test", "bad\rvalue");
    assert(!carriage_return && carriage_return.error() == HeaderError::invalid_value);
    const auto line_feed = headers.append("X-Test", "bad\nvalue");
    assert(!line_feed && line_feed.error() == HeaderError::invalid_value);
    const auto nul_value = headers.append("X-Test", std::string_view("a\0b", 3));
    assert(!nul_value && nul_value.error() == HeaderError::invalid_value);

    assert(headers.size() == 0);
}

void test_configured_field_and_byte_limits() {
    Headers field_limited(HeaderOptions{1, 100});
    assert(field_limited.append("A", "1"));
    const auto too_many = field_limited.append("B", "2");
    assert(!too_many && too_many.error() == HeaderError::too_many_fields);
    assert(field_limited.size() == 1);

    // The header's name and value each contribute to the configured byte cap.
    Headers byte_limited(HeaderOptions{10, 4});
    assert(byte_limited.append("A", "12"));
    const auto too_many_bytes = byte_limited.append("B", "12");
    assert(!too_many_bytes && too_many_bytes.error() == HeaderError::too_many_bytes);
    assert(byte_limited.size() == 1);

    Headers set_limited(HeaderOptions{4, 20});
    assert(set_limited.append("X", "one"));
    assert(set_limited.append("x", "two"));
    assert(set_limited.set("X", "replacement"));
    assert(set_limited.size() == 1);
    assert(set_limited.first("x") && *set_limited.first("x") == "replacement");
}

void test_values_are_owned() {
    Headers headers;
    {
        std::string name = "X-Owned";
        std::string value = "stored value";
        assert(headers.append(name, value));
        name.assign("changed");
        value.assign("overwritten");
    }

    const auto first = headers.first("x-owned");
    assert(first && *first == "stored value");
    assert(headers.entries().front().name == "X-Owned");
    assert(headers.entries().front().value == "stored value");
}

} // namespace

int main() {
    test_case_insensitive_lookups_and_ordered_values();
    test_append_set_erase_and_empty_values();
    test_invalid_names_and_values();
    test_configured_field_and_byte_limits();
    test_values_are_owned();
}
