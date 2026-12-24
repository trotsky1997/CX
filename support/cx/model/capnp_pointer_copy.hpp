// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp.hpp"

namespace cx::model::capnp::pointer_copy_impl {
namespace wire = ::cx::model::capnp::impl;

// Copies the object addressed by source into a new message. Struct data words,
// pointer fields, list element representation, and null pointers are retained.
wire::Result<::cx::Buffer> copy(wire::PointerReader source,
                                wire::Limits limits = {});

} // namespace cx::model::capnp::pointer_copy_impl

#ifndef CX_MODEL_CAPNP_POINTER_COPY_BUILDING_MODULE
namespace cx::model::capnp {
using pointer_copy_impl::copy;
}
#endif
