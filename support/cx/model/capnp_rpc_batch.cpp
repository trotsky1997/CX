// SPDX-License-Identifier: Apache-2.0
#include "capnp_rpc_batch.hpp"

namespace cx::model::capnp::rpc {
std::expected<std::vector<BatchReply>,Error> call_batch(Capability& target,
    std::vector<BatchCall> calls,std::stop_token stop,std::size_t max_calls) {
    if(calls.size()>max_calls)return std::unexpected(Error{ErrorCode::limit,"Local RPC batch call limit"});
    std::vector<BatchReply> results;
    results.reserve(calls.size());
    for(const auto& call:calls) {
        if(stop.stop_requested()) {
            results.emplace_back(std::unexpected(Error{ErrorCode::cancelled,"Local RPC batch cancelled"}));
            continue;
        }
        results.push_back(target.call(call.interface_id,call.method_id,call.parameters.bytes(),stop));
    }
    return results;
}
}

