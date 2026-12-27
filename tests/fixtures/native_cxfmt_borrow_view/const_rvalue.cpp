// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_owned_view.hpp"
int main(){
    const std::string source("abc");
    return cx::fmt::detail::borrow_format_bytes(static_cast<const std::string&&>(source)).size();
}
