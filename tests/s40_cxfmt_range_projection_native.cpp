// SPDX-License-Identifier: Apache-2.0
#include "../src/cxfmt_range_projection.hpp"
#include <limits>

bool matching(int begin,int end,std::size_t expected_begin,std::size_t expected_end) {
    const auto result=cx::detail::project_format_range_values(begin,end);
    return result && result->begin==expected_begin && result->end==expected_end;
}
bool rejecting(int begin,int end) {
    try {
        (void)cx::detail::project_format_range_values(begin,end);
        return false;
    } catch(const std::invalid_argument& error) {
        return std::string_view(error.what())==
            "format byte range requires both ordered, nonnegative endpoints";
    }
}
int main() {
    if(cx::detail::project_format_range_values(-1,-1))return 1;
    if(!matching(0,0,0,0))return 2;
    if(!matching(9,17,9,17))return 3;
    const int max=(std::numeric_limits<int>::max)();
    if(!matching(max,max,static_cast<std::size_t>(max),static_cast<std::size_t>(max)))return 4;
    if(!rejecting(-1,5)||!rejecting(0,-1)||!rejecting(-2,-2)||!rejecting(3,2))return 5;
    if(cx::detail::project_format_range_values(-1,-1))return 6;
    return 42;
}
