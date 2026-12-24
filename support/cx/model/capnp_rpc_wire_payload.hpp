// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_rpc_wire_contract.hpp"

namespace cx::model::capnp::rpc::standard {

// Payload content is copied into the destination arena. Decoding returns owned
// content and descriptors, independent of the reader's input storage.
wire::Result<void> encode_payload(wire::PointerBuilder destination,
                                  const Payload& payload, wire::Limits limits);
wire::Result<Payload> decode_payload(wire::PointerReader source, wire::Limits limits);

} // namespace cx::model::capnp::rpc::standard
