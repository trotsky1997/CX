// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_range_options.hpp"
#include <cassert>

int main() {
    using namespace cx;
    const auto parse = [](const Strings& arguments) {
        Options options;
        cli::Command command("fmt", "format");
        register_format_range_options(command, options);
        Strings argv{"cx", "fmt"};
        argv.insert(argv.end(), arguments.begin(), arguments.end());
        assert(command.parse(argv));
        return project_format_range(options);
    };
    assert(!parse({}));
    const auto zero = parse({"--start-byte","0","--end-byte","0"});
    assert(zero && zero->begin == 0 && zero->end == 0);
    const auto normal = parse({"--start-byte","9","--end-byte","17"});
    assert(normal && normal->begin == 9 && normal->end == 17);
    for (const Strings& bad : {Strings{"--start-byte","0"}, Strings{"--end-byte","0"},
        Strings{"--start-byte","-1","--end-byte","0"}}) {
        bool rejected = false;
        try { (void)parse(bad); } catch (const cli::Invalid&) { rejected = true; }
        assert(rejected);
    }
    bool reversed = false;
    try { (void)parse({"--start-byte","3","--end-byte","2"}); }
    catch (const std::invalid_argument&) { reversed = true; }
    assert(reversed);
}
