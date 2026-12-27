// SPDX-License-Identifier: Apache-2.0
#include <cx/native_unexpected.hpp>
#include "dispatch_error.hpp"
int main(){std::unexpected<cxrt::DispatchError> rejected;return 42;}
