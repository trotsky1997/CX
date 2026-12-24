// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/core/owned_line_stream.hpp"

#include <array>
#include <cassert>
#include <cstddef>
#include <string>
#include <utility>

namespace {
struct FakeReader {
    using error_type = int;
    std::string input;
    std::size_t at{};
    std::size_t fragment{1};

    cx::Result<cx::io::Read, int> read_some(cx::MutableBytes out) {
        const std::size_t count = std::min({out.size(), fragment, input.size() - at});
        for (std::size_t i = 0; i < count; ++i)
            out[i] = static_cast<std::byte>(static_cast<unsigned char>(input[at + i]));
        at += count;
        return cx::io::Read{count, at == input.size()};
    }
};
}

int main() {
    FakeReader reader{"one\r\ntwo\nlast", 0, 1};
    cx::io::OwnedLineStreamOptions options;
    options.line.buffer_bytes = 3;
    options.line.max_line_bytes = 16;
    cx::io::OwnedLineStream stream(reader, options);

    auto first = stream.next();
    assert(first && *first && (**first).text.utf8() == "one");
    assert((**first).source_offset == 0 && (**first).terminated);
    auto second = stream.next();
    assert(second && *second && (**second).text.utf8() == "two");
    assert((**second).source_offset == 5 && (**second).terminated);
    auto third = stream.next();
    assert(third && *third && (**third).text.utf8() == "last");
    assert((**third).source_offset == 9 && !(**third).terminated);
    auto end = stream.next();
    assert(end && !*end);

    FakeReader limited{"abc\ndef", 0, 2};
    options.max_source_bytes = 4;
    cx::io::OwnedLineStream bounded(limited, options);
    auto line = bounded.next();
    assert(line && *line && (**line).text.utf8() == "abc");
    auto exhausted = bounded.next();
    assert(!exhausted && exhausted.error().reason ==
           cx::io::OwnedLineStreamFailure::byte_budget_exceeded);

    FakeReader no_final{"tail", 0, 2};
    options.max_source_bytes = 16;
    options.allow_final_incomplete_line = false;
    cx::io::OwnedLineStream strict(no_final, options);
    auto ignored = strict.next();
    assert(ignored && !*ignored);
}
