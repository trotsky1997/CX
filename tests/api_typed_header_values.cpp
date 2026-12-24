// SPDX-License-Identifier: Apache-2.0
#include <cx/api/typed_header_values.hpp>

#include <cassert>
#include <optional>
#include <string>
#include <vector>

int main() {
    cx::http::Request request{};
    auto first = request.headers.append("X-Count", "12");
    auto other = request.headers.append("Other", "ignored");
    auto second = request.headers.append("x-count", "34");
    assert(first && other && second);
    auto counts = cx::api::header_values<int>(request, "X-COUNT");
    assert(counts && (*counts == std::vector<int>{12, 34}));

    auto missing = cx::api::header_values<int>(request, "Absent");
    assert(!missing);
    assert(missing.error().location == "header");
    assert(missing.error().name == "Absent");
    assert(missing.error().code == "missing");

    auto bad = request.headers.append("X-count", "7x");
    assert(bad);
    auto invalid = cx::api::header_values<int>(request, "x-count");
    assert(!invalid);
    assert(invalid.error().location == "header");
    assert(invalid.error().name == "x-count");
    assert(invalid.error().code == "invalid_integer");
    assert(invalid.error().offset == 1);

    auto optional = cx::api::header_values<std::optional<int>>(request, "Absent");
    assert(optional && optional->empty());
    auto optional_invalid = cx::api::header_values<std::optional<int>>(request, "X-Count");
    assert(!optional_invalid && optional_invalid.error().code == "invalid_integer");

    auto text_first = request.headers.append("X-Text", "a,b");
    auto text_second = request.headers.append("x-text", "");
    assert(text_first && text_second);
    auto text = cx::api::header_values<std::string>(request, "X-TEXT");
    assert(text && (*text == std::vector<std::string>{"a,b", ""}));
}
