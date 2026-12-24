// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "capnp_service_router.hpp"
#include <vector>

namespace cx::model::capnp::rpc {
struct BatchCall {
    std::uint64_t interface_id;
    std::uint16_t method_id;
    ::cx::Buffer parameters;
};
using BatchReply = std::expected<::cx::Buffer,Error>;

// Sequential caller-owned local capability dispatch. Each submitted call
// retains its corresponding independent result, in submission order.
std::expected<std::vector<BatchReply>,Error> call_batch(Capability&,std::vector<BatchCall>,
    std::stop_token stop={},std::size_t max_calls=128);
}

