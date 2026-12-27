// SPDX-License-Identifier: Apache-2.0
#include <expected>
using Storage=cx::rt::native_expected_detail::storage<unsigned,unsigned>;
int main(){Storage rejected(0u,5u);return 42;}
