// SPDX-License-Identifier: Apache-2.0
#include "cx/http/chunk.hpp"

#include <cassert>
#include <string_view>
#include <type_traits>

static_assert(!std::is_convertible_v<cx::http::HeaderOptions, cx::http::Headers>);

int main() {
    cx::http::ChunkEncoder encoder;
    const auto terminal = encoder.finish();
    assert(terminal && terminal->size() == 5);
    assert((std::string_view{reinterpret_cast<const char*>(terminal->data()), terminal->size()} == "0\r\n\r\n"));
    assert(encoder.is_finished());
    const auto second = encoder.finish();
    assert(!second && second.error() == cx::http::ChunkError::already_finished);

    cx::http::Headers trailers;
    assert(trailers.append("X-End", "yes"));
    constexpr std::string_view expected = "0\r\nX-End: yes\r\n\r\n";
    cx::http::ChunkOptions options;
    options.max_encoded_bytes = expected.size();
    cx::http::ChunkEncoder exact(options);
    auto final = exact.finish(trailers);
    assert(final && final->size() == expected.size());
    assert((std::string_view{reinterpret_cast<const char*>(final->data()), final->size()} == expected));
    assert(exact.is_finished() && exact.encoded_bytes() == expected.size());
    auto repeated = exact.finish(trailers);
    assert(!repeated && repeated.error() == cx::http::ChunkError::already_finished);

    --options.max_encoded_bytes;
    cx::http::ChunkEncoder short_budget(options);
    auto rejected = short_budget.finish(trailers);
    assert(!rejected && rejected.error() == cx::http::ChunkError::output_limit_exceeded);
    assert(short_budget.has_failed() && short_budget.encoded_bytes() == 0);
    auto retry = short_budget.finish();
    assert(!retry && retry.error() == cx::http::ChunkError::encoder_failed);
}
