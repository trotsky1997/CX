// SPDX-License-Identifier: Apache-2.0
#include "../src/cxfmt_range_options.hpp"

bool matching(cx::Options& options,int begin,int end,std::size_t expected_begin,std::size_t expected_end) {
    options.format_start=begin;
    options.format_end=end;
    const auto result=cx::project_format_range(options);
    return result && result->begin==expected_begin && result->end==expected_end;
}
bool rejecting(cx::Options& options,int begin,int end) {
    options.format_start=begin;
    options.format_end=end;
    try {
        (void)cx::project_format_range(options);
        return false;
    } catch(const std::invalid_argument& error) {
        return std::string_view(error.what())==
            "format byte range requires both ordered, nonnegative endpoints";
    }
}
int main() {
    cx::Options options;
    if(cx::project_format_range(options))return 1;
    if(!matching(options,0,0,0,0))return 2;
    if(!matching(options,9,17,9,17))return 3;
    const int max=(std::numeric_limits<int>::max)();
    if(!matching(options,max,max,static_cast<std::size_t>(max),static_cast<std::size_t>(max)))return 4;
    if(!rejecting(options,-1,5)||!rejecting(options,0,-1)||
       !rejecting(options,-2,-2)||!rejecting(options,3,2))return 5;
    options.format_start=-1;
    options.format_end=-1;
    if(cx::project_format_range(options))return 6;
    return 42;
}
