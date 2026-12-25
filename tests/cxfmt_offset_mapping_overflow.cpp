// SPDX-License-Identifier: Apache-2.0
#include "cxfmt.hpp"
#include <cassert>
#include <limits>
#include <stdexcept>
int main() {
    using namespace cx::fmt;
    const auto max = (std::numeric_limits<std::size_t>::max)();
    assert(map_offset(max, {}) == max);
    // The large unchanged source distance is virtual; no source allocation.
    const std::vector<Edit> insertion{{{0,0},"x"}};
    assert(map_offset(max-1,insertion) == max);
    bool overflow = false;
    try { (void)map_offset(max,insertion); }
    catch (const std::overflow_error&) { overflow = true; }
    assert(overflow);
    const std::vector<Edit> end_insertion{{{max,max},"x"}};
    assert(map_offset(max,end_insertion,Bias::left) == max);
    overflow = false;
    try { (void)map_offset(max,end_insertion,Bias::right); }
    catch (const std::overflow_error&) { overflow = true; }
    assert(overflow);
    const std::vector<Edit> removal{{{1,max-1},""}};
    assert(map_offset(max,removal) == 2);
}
