// SPDX-License-Identifier: Apache-2.0
namespace independent { using Amount = int; }
namespace stable_aux = independent;
int auxiliary() {
    stable_aux::Amount value = 11;
    return missing_name;
}
