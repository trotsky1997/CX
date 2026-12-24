// SPDX-License-Identifier: Apache-2.0
#include "../src/cxdbg_dwarf_lines.hpp"

#include <array>
#include <cassert>
#include <cstdint>
#include <vector>

namespace {
void u32(std::vector<std::uint8_t>& data, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8)
        data.push_back(static_cast<std::uint8_t>(value >> shift));
}

std::vector<std::uint8_t> unit(std::uint8_t version) {
    constexpr std::array<std::uint8_t, 12> opcode_lengths{0, 1, 1, 1, 1, 0, 0, 0, 1, 0, 0, 1};
    std::vector<std::uint8_t> header{1};
    if (version >= 4) header.push_back(1);
    header.insert(header.end(), {1, 0xfb, 14, 13});
    header.insert(header.end(), opcode_lengths.begin(), opcode_lengths.end());
    if (version == 5) {
        header.insert(header.end(), {1, 1, 0x1f, 1});
        u32(header, 0); // Directory path in .debug_line_str.
        header.insert(header.end(), {2, 1, 0x1f, 2, 0x0b, 1});
        u32(header, 5); // File path in .debug_line_str.
        header.push_back(0); // Directory index.
    } else {
        header.insert(header.end(), {0, 'a', '.', 'c', 0, 0, 0, 0, 0});
    }

    std::vector<std::uint8_t> body{version, 0};
    if (version == 5) body.insert(body.end(), {4, 0});
    u32(body, static_cast<std::uint32_t>(header.size()));
    body.insert(body.end(), header.begin(), header.end());
    body.insert(body.end(), {0, 5, 2, 0, 0x10, 0, 0}); // DW_LNE_set_address(0x1000).
    if (version == 5) body.insert(body.end(), {4, 0}); // DW_LNS_set_file(0).
    body.insert(body.end(), {1, 2, 2, 3, 1, 1, 2, 2, 0, 1, 1});

    std::vector<std::uint8_t> result;
    u32(result, static_cast<std::uint32_t>(body.size()));
    result.insert(result.end(), body.begin(), body.end());
    return result;
}
}

int main() {
    using namespace cx::debug;
    const auto v2 = parse_dwarf_line(unit(2), 4);
    assert(v2 && v2.ranges.size() == 2);
    assert(v2.ranges[0].begin == 0x1000 && v2.ranges[0].end == 0x1002);
    assert(v2.ranges[0].source_path == "a.c" && v2.ranges[0].line == 1);
    assert(v2.ranges[1].end == 0x1004 && v2.ranges[1].line == 2);

    constexpr std::array<std::uint8_t, 10> line_strings{'/', 's', 'r', 'c', 0, 'v', '5', '.', 'c', 0};
    const auto v5 = parse_dwarf_line(unit(5), 8, 4096, 32, line_strings);
    assert(v5 && v5.ranges.size() == 2);
    assert(v5.ranges[0].source_path == "/src/v5.c" && v5.ranges[1].line == 2);

    auto unsupported = unit(2);
    unsupported[4] = 6;
    assert(parse_dwarf_line(unsupported, 4).error == DwarfLineErrorCode::unsupported_version);
}
