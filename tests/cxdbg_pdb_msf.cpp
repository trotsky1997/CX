// SPDX-License-Identifier: Apache-2.0
#include "../src/cxdbg_pdb_msf.hpp"

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <variant>
#include <vector>

namespace {
using namespace cx::debug;

void put32(std::span<std::byte> data, std::size_t pos, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i)
        data[pos + i] = std::byte((value >> (8 * i)) & 255);
}

// Four 512-byte blocks. The last block contains only three bytes.
std::array<std::byte, 1539> tiny_msf() {
    std::array<std::byte, 1539> data{};
    constexpr unsigned char magic[] = {
        'M','i','c','r','o','s','o','f','t',' ','C','/','C','+', '+',' ',
        'M','S','F',' ','7','.','0','0','\r','\n',0x1a,'D','S',0,0,0
    };
    for (std::size_t i = 0; i < sizeof(magic); ++i) data[i] = std::byte(magic[i]);
    put32(data, 32, 512);
    put32(data, 36, 1);
    put32(data, 40, 4);
    put32(data, 44, 24);
    put32(data, 52, 1);
    put32(data, 512, 2);       // Directory block.
    put32(data, 1024, 4);      // Four streams.
    put32(data, 1028, 3);      // Stream 0.
    put32(data, 1032, 0xffffffffu); // Absent stream.
    put32(data, 1036, 0);      // Empty stream.
    put32(data, 1040, 0);      // Another empty stream.
    put32(data, 1044, 3);      // Stream 0 block.
    data[1536] = std::byte{0x41};
    data[1537] = std::byte{0x00};
    data[1538] = std::byte{0xff};
    return data;
}

void expect_error(const MsfStreamResult& result, MsfErrorCode code, std::uint64_t offset) {
    assert(std::holds_alternative<MsfError>(result));
    const auto error = std::get<MsfError>(result);
    assert(error.code == code && error.offset == offset);
}
} // namespace

int main() {
    using namespace cx::debug;
    auto data = tiny_msf();
    auto result = extract_msf_stream(data, 0);
    assert(std::holds_alternative<std::vector<std::byte>>(result));
    const auto& bytes = std::get<std::vector<std::byte>>(result);
    assert((bytes == std::vector<std::byte>{std::byte{0x41}, std::byte{0}, std::byte{0xff}}));
    data[1536] = std::byte{0};
    assert(bytes[0] == std::byte{0x41});
    auto empty = extract_msf_stream(data, 2);
    assert(std::get<std::vector<std::byte>>(empty).empty());
    expect_error(extract_msf_stream(data, 1), MsfErrorCode::absent_stream, 1032);
    expect_error(extract_msf_stream(data, 4), MsfErrorCode::stream_out_of_range, 1024);
    expect_error(extract_msf_stream(std::span(data).first(10), 0), MsfErrorCode::truncated, 10);
    data[0] = std::byte{0};
    expect_error(extract_msf_stream(data, 0), MsfErrorCode::bad_signature, 0);
    data = tiny_msf();
    put32(data, 32, 513);
    expect_error(extract_msf_stream(data, 0), MsfErrorCode::invalid_superblock, 32);
    data = tiny_msf();
    put32(data, 512, 4);
    expect_error(extract_msf_stream(data, 0), MsfErrorCode::invalid_block, 512);
    data = tiny_msf();
    put32(data, 1044, 4);
    expect_error(extract_msf_stream(data, 0), MsfErrorCode::invalid_block, 1044);
    data = tiny_msf();
    put32(data, 1028, 4);
    expect_error(extract_msf_stream(data, 0), MsfErrorCode::truncated, 1539);
    data = tiny_msf();
    MsfLimits limits;
    limits.max_extracted_bytes = 2;
    expect_error(extract_msf_stream(data, 0, limits), MsfErrorCode::limit_exceeded, 1028);
    data = tiny_msf();
    put32(data, 44, 20);
    expect_error(extract_msf_stream(data, 0), MsfErrorCode::invalid_directory, 1539);
}
