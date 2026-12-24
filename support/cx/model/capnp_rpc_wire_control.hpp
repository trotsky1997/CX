// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_rpc_wire_contract.hpp"

namespace cx::model::capnp::rpc::standard {

// Each codec operates on the corresponding RPC arm's struct pointer.
wire::Result<void> encode_bootstrap(wire::PointerBuilder, const Bootstrap&);
wire::Result<Bootstrap> decode_bootstrap(wire::PointerReader);
wire::Result<void> encode_finish(wire::PointerBuilder, const Finish&);
wire::Result<Finish> decode_finish(wire::PointerReader);
wire::Result<void> encode_release(wire::PointerBuilder, const Release&);
wire::Result<Release> decode_release(wire::PointerReader);

} // namespace cx::model::capnp::rpc::standard
