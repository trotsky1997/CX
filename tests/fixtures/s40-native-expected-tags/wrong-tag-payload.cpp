// SPDX-License-Identifier: Apache-2.0
#include <expected>
#include "dispatch_error.hpp"
using Storage=cx::rt::native_expected_detail::storage<std::uint64_t,cxrt::DispatchError>;
using ErrorTag=cx::rt::native_expected_detail::error_tag;
int main(){Storage rejected(ErrorTag::select,std::uint64_t(5));return 42;}
