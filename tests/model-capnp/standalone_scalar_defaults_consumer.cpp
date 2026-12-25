// SPDX-License-Identifier: Apache-2.0
#include "standalone_scalar_defaults.hpp"
#include <cassert>
#include <iostream>
int main() {
    example::Sample sample{};
    assert(sample.name.empty() && sample.values.empty());
    assert(sample.count == 7 && sample.shade == example::Shade::blue &&
           sample.signedValue == -12 && sample.flag && sample.fraction == 1.5f);
    assert(example::Sample_count_metadata.ordinal == 1 && example::Sample_fraction_metadata.ordinal == 6);
    std::cout << "count=" << sample.count << " enum=" << static_cast<unsigned>(sample.shade)
              << " signed=" << sample.signedValue << " bool=" << sample.flag
              << " fraction=" << sample.fraction << " initialized_fields=5 ordinal_checks=2\n";
}
