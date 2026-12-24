// SPDX-License-Identifier: Apache-2.0
#include "catalog_gzip_writer.hpp"
#include "native_catalog_extensions.hpp"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using cx::upstream_native::decode_catalog_gzip;
using cx::upstream_native::encode_catalog_gzip;

void require(bool condition, const char *message) {
    if (!condition) throw std::runtime_error(message);
}

template <class F> void require_compression_failure(F &&operation) {
    try {
        operation();
    } catch (const cx::internal::Failure &failure) {
        require(failure.code == "catalog_compression", "unexpected failure code");
        return;
    }
    throw std::runtime_error("expected catalog_compression failure");
}

void round_trip(std::string_view input) {
    const auto compressed = encode_catalog_gzip(input, input.size(), input.size() * 2 + 1024);
    require(compressed.size() >= 2, "missing gzip header");
    require(static_cast<unsigned char>(compressed[0]) == 0x1f &&
            static_cast<unsigned char>(compressed[1]) == 0x8b, "invalid gzip magic");
    require(decode_catalog_gzip(compressed, input.size()) == input, "round trip mismatch");
    require_compression_failure([&] { decode_catalog_gzip(compressed, input.size() - 1); });
}

void run_tests() {
    round_trip("{\"name\":\"alpha\"}\n{\"name\":\"beta\"}\n");
    round_trip(std::string_view("a\0b\xff\n", 5));

    // Deterministic data spanning many writer chunks, including embedded NULs.
    std::string large;
    std::uint32_t state = 123456789u;
    for (std::size_t i = 0; i < 300000; ++i) {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        large.push_back(static_cast<char>(state & 255u));
    }
    round_trip(large);

    require_compression_failure([] { encode_catalog_gzip({}, 0, 0); });
    require_compression_failure([] { encode_catalog_gzip("abc", 2, 1024); });
    require_compression_failure([] { encode_catalog_gzip("abc", 3, 0); });
    const auto encoded = encode_catalog_gzip("abc", 3, 1024);
    const auto at_limit = encode_catalog_gzip("abc", 3, encoded.size());
    require(at_limit.size() == encoded.size(), "exact compressed limit mismatch");
    require(decode_catalog_gzip(at_limit, 3) == "abc", "exact limit round trip failed");
    require_compression_failure([&] { encode_catalog_gzip("abc", 3, encoded.size() - 1); });
}
} // namespace

int main() {
    run_tests();
    return 0;
}
