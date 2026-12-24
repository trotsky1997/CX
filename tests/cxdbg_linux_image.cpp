// SPDX-License-Identifier: Apache-2.0
#include "../src/cxdbg_linux_image.hpp"
#include <cassert>
#include <string>

using namespace cx::debug::linux_image;

int main() {
    const std::string path = "/tmp/a program";
    const std::vector<Segment> pie{{0, 0, 0x1000, 0x1000, false},
                                   {0x2000, 0x2000, 0x900, 0x900, true}};
    const auto relocated = resolve(
        "55555000-55556000 r--p 00000000 08:01 7 /tmp/a program\n"
        "55557000-55558000 r-xp 00002000 08:01 7 /tmp/a program\n"
        "55558000-55559000 r--p 00002000 08:01 7 /tmp/a program\n",
        path, pie, 0x1000);
    assert(relocated && relocated.image->bias == 0x55555000);
    assert(relocated.image->executable_ranges.size() == 1);
    assert(relocated.image->executable_ranges[0].begin == 0x55557000);

    const std::vector<Segment> non_pie{{0x400000, 0x400000, 0x1000, 0x1000, true}};
    const auto fixed = resolve("00400000-00401000 r-xp 00400000 08:01 8 /tmp/a program\n",
                               path, non_pie, 0x1000);
    assert(fixed && fixed.image->bias == 0);

    const std::vector<Segment> offset_exec{{0x2800, 0x3800, 0x800, 0x800, true}};
    const auto offset = resolve("70003000-70004000 r-xp 00002000 08:01 9 /tmp/a program\n",
                                path, offset_exec, 0x1000);
    assert(offset && offset.image->bias == 0x70000000);
    assert(offset.image->executable_ranges[0].begin == 0x70003800);

    const auto missing = resolve("70003000-70004000 r-xp 00002000 08:01 9 /tmp/other\n",
                                 path, offset_exec, 0x1000);
    assert(!missing && missing.error == Error::missing_mapping);

    const auto ambiguous = resolve(
        "70003000-70004000 r-xp 00002000 08:01 9 /tmp/a program\n"
        "71003000-71004000 r-xp 00002000 08:01 9 /tmp/a program\n",
        path, offset_exec, 0x1000);
    assert(!ambiguous && ambiguous.error == Error::ambiguous_mapping);
}
