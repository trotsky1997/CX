// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "capnp_rpc_wire_contract.hpp"

namespace cx::model::capnp::rpc::standard {
// Recursively copies native Cap'n Proto RPC pointer content (null, struct, list,
// or capability index < capability_count) from source to target within limits.
wire::Result<void> copy_rpc_content(wire::PointerReader source, wire::PointerBuilder target,
                                    std::size_t capability_count, wire::Limits limits);
}
