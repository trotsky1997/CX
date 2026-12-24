// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_rpc_wire_contract.hpp"
#include <span>

namespace cx::model::capnp::rpc::standard {

struct ResultCapability {
    std::uint32_t descriptor_index;
    std::uint32_t sender_hosted_id;
};

// Select a capability from one caller-owned returned payload. Each field is a
// struct pointer-section index. An empty path requires an explicit root
// capability. Only senderHosted descriptors are supported.
// The payload must remain alive throughout the call. No connection state is used.
[[nodiscard]] wire::Result<ResultCapability> select_result_capability(
    const Payload& payload, std::span<const std::uint16_t> pointer_fields,
    wire::Limits limits = {});

} // namespace cx::model::capnp::rpc::standard
