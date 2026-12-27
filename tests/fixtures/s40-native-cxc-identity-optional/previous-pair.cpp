// SPDX-License-Identifier: Apache-2.0
#include <string>
#include <optional>
struct PreviousIdentity { std::string version,triple; };
static_assert(sizeof(PreviousIdentity)==80&&alignof(PreviousIdentity)==8);
std::optional<PreviousIdentity> value;
