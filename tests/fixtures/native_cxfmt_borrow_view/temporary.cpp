// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_owned_view.hpp"
int main(){return cx::fmt::detail::borrow_format_bytes(std::string("abc")).size();}
