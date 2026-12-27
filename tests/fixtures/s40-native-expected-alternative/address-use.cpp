// SPDX-License-Identifier: Apache-2.0
#include <cx/native_expected_alternative.hpp>
#include "dispatch_error.hpp"
using Rule=cx::rt::native_expected_detail::alternative<cxrt::DispatchError>;
int main(){const bool* address=&Rule::valid;return *address?42:1;}
