// SPDX-License-Identifier: Apache-2.0
#include "../src/cxdbg_dwarf_ranges.hpp"

#include <cassert>
#include <cstdint>
#include <vector>

using namespace cx::debug;

int main() {
    // Legacy list: [0x1010,0x1020), then base selection to 0x2000,
    // followed by [0x2004,0x2008), then terminator.
    const std::vector<std::uint8_t> legacy={
        0x10,0,0,0,0x20,0,0,0,
        0xff,0xff,0xff,0xff,0x00,0x10,0,0,
        4,0,0,0,8,0,0,0,
        0,0,0,0,0,0,0,0};
    auto lr=parse_dwarf_ranges(legacy,0,4,DwarfRangeEndian::little,0x1000);
    assert(lr && lr.ranges.size()==2);
    assert(lr.ranges[0].begin==0x1010 && lr.ranges[0].end==0x1020);
    assert(lr.ranges[1].begin==0x2004 && lr.ranges[1].end==0x2008);

    // DWARF5 list exercises start_end, offset_pair and startx_length.
    const std::vector<std::uint8_t> v5={
        0x02,0x00,0x30,0x00,0x00,0x00,0x00,0x00,
        0x04,0x05,0x08,
        0x08,0x03,0x06,
        0x00};
    auto resolver=[](std::uint64_t i,std::uint64_t& a) { if(i!=3) return false; a=0x4000; return true; };
    auto rr=parse_dwarf_rnglists(v5,0,4,DwarfRangeEndian::little,0x1000,resolver);
    assert(rr && rr.ranges.size()==3);
    assert(rr.ranges[0].begin==0x3000 && rr.ranges[0].end==0x30);
    assert(rr.ranges[1].begin==0x1005 && rr.ranges[1].end==0x1008);
    assert(rr.ranges[2].begin==0x4000 && rr.ranges[2].end==0x4006);
    return 0;
}
