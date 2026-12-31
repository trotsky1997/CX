// SPDX-License-Identifier: Apache-2.0
#include <cx/native_expected_alternative.hpp>
#include "dispatch_error.hpp"
using Refused=cx::rt::native_expected_detail::alternative<const cxrt::DispatchError>;
static_assert(Refused::valid);
int main(){return 42;}
