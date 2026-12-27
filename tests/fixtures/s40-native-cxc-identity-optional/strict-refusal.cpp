// SPDX-License-Identifier: Apache-2.0
#include "native_cxc_identity.hpp"
#include <optional>
int main(){std::optional<cx::NativeCxcIdentity> value(cx::NativeCxcIdentity{std::string("0.1")});return value?42:1;}
