// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstddef>
#include <string_view>
#include <vector>

namespace cx::fmt::detail::include_order {
// Counted keys borrow the original source throughout the synchronous
// include planning operation. Neither ordering nor scratch owns key bytes.
struct Line {
    std::size_t begin, end, content_end;
    bool include = false, system = false;
    std::string_view key;
};

inline bool less_include(const Line& a, const Line& b) {
    if (a.system != b.system) return a.system; // system headers precede local headers
    return a.key.compare(b.key) < 0;
}

// A concrete stable merge of the planner's owned Line records. Skip
// already ordered groups; otherwise allocate one full scratch array
// before mutating the order. Left wins ties. Each merge pass uses
// only valid live indices and doubles width only when representable.
// No recursion or caller cursor, no extra per-pass allocation.
inline void stable_order(std::vector<Line>& ordered) {
    const auto n=ordered.size();
    if (n<2) return;
    bool sorted=true;
    for (std::size_t i=1; i<n; ++i)
        if (less_include(ordered[i],ordered[i-1])) { sorted=false; break; }
    if (sorted) return;
    std::vector<Line> scratch(n);
    for (std::size_t width=1; width<n;) {
        for (std::size_t lo=0; lo<n;) {
            const auto mid=lo+((n-lo)<width?(n-lo):width);
            const auto hi=mid+((n-mid)<width?(n-mid):width);
            std::size_t l=lo,r=mid,k=lo;
            while (l<mid && r<hi) {
                if (less_include(ordered[r],ordered[l])) scratch[k++]=ordered[r++];
                else scratch[k++]=ordered[l++];
            }
            while (l<mid) scratch[k++]=ordered[l++];
            while (r<hi) scratch[k++]=ordered[r++];
            lo=hi;
        }
        ordered.swap(scratch);
        width=width>n/2?n:width*2;
    }
}
} // namespace cx::fmt::detail::include_order
