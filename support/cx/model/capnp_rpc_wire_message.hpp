// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_rpc_wire_contract.hpp"

namespace cx::model::capnp::rpc::standard {

// Encodes one rpc.capnp Message as an unpacked Cap'n Proto frame.
wire::Result<::cx::Buffer> encode_message(const Message& message, wire::Limits limits);

// Decodes one complete unpacked Cap'n Proto frame containing an rpc.capnp Message.
wire::Result<Message> decode_message(::cx::Bytes bytes, wire::Limits limits);

} // namespace cx::model::capnp::rpc::standard
