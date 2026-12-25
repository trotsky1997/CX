// SPDX-License-Identifier: Apache-2.0
// Independent real source, linked but not called by the other TU.
namespace independent {
using Amount = int;
Amount answer() {
    Amount value = 11;
    return value;
}
}
namespace stable_aux = independent;
using Amount = stable_aux::Amount;
int auxiliary() {
    Amount result = stable_aux::answer();
    {
        using Amount = int;
        Amount result = 7;
        if (result != 7) return 1;
    }
    if (result != 11) return 2;
    return result;
}
