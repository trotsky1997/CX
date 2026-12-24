// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_capnp_annotations.hpp"
namespace cx::fmt::detail {
Result format_capnp_annotations(std::string_view source,const Style& style) {
    return format(source,Language::capnp,style);
}
}
