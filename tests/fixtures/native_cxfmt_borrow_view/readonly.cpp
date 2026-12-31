// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_owned_view.hpp"
int main(){
    std::string owner("abc");
    cx::fmt::detail::borrow_format_bytes(owner)[0]='x';
    return 42;
}
