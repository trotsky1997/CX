// SPDX-License-Identifier: Apache-2.0
#include <cx/native_expected_storage.hpp>
using Storage=cx::rt::native_expected_detail::storage<unsigned,unsigned>;
int main(){Storage rejected{.value=5u,.error=6u};return 42;}
