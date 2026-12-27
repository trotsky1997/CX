// SPDX-License-Identifier: Apache-2.0
#include <cx/native_expected_storage.hpp>
#include "dispatch_error.hpp"
using Storage=cx::rt::native_expected_detail::storage<std::uint64_t,cxrt::DispatchError>;
int main(){Storage rejected{.error=std::uint64_t(5)};return 42;}
