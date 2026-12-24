// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_rpc_wire_contract.hpp"

namespace cx::model::capnp::rpc::standard {

// Encodes/decodes the MessageTarget union arm using the rpc.capnp wire layout.
wire::Result<void> encode_target(wire::PointerBuilder target, const Target& value);
wire::Result<Target> decode_target(wire::PointerReader target);

// Encodes/decodes PromisedAnswer, including its bounded getPointerField transform.
wire::Result<void> encode_promised_answer(
    wire::PointerBuilder answer, std::uint32_t question_id,
    const std::vector<std::uint16_t>& pointer_fields);
wire::Result<Target> decode_promised_answer(wire::PointerReader answer);

} // namespace cx::model::capnp::rpc::standard
