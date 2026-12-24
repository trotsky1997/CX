// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/model/capnp_rpc_wire_return.hpp"
#include <cstdlib>
#include <utility>

namespace rpc = cx::model::capnp::rpc::standard;
namespace wire = cx::model::capnp::impl;

namespace {
void require(bool condition) {
    if (!condition) std::abort();
}

template<class T>
T take(wire::Result<T> result) {
    require(result.has_value());
    return std::move(*result);
}

void require_ok(wire::Result<void> result) {
    require(result.has_value());
}

void test_results() {
    wire::Builder content_builder;
    auto content = take(content_builder.root().init_struct({1, 0}));
    require_ok(content.set_scalar<std::uint32_t>(0, 1234));
    rpc::Return value;
    value.answer = 42;
    value.release_parameter_caps = false;
    value.no_finish_needed = true;
    value.results.content = take(content_builder.finish());
    wire::Builder builder;
    require_ok(rpc::encode_return(builder.root(), value));
    auto bytes = take(builder.finish());
    auto reader = take(wire::Reader::parse(bytes));
    auto decoded = take(rpc::decode_return(reader.root()));
    require(decoded.kind == rpc::ReturnKind::results);
    require(decoded.answer == 42);
    require(!decoded.release_parameter_caps && decoded.no_finish_needed);
    require(!decoded.results.content_is_capability && decoded.results.capabilities.empty());
    auto content_reader = take(wire::Reader::parse(decoded.results.content));
    auto object = take(content_reader.root().as_struct());
    require(take(object.scalar<std::uint32_t>(0)) == 1234);
}

void test_exception() {
    rpc::Return value;
    value.answer = 7;
    value.kind = rpc::ReturnKind::exception;
    value.exception = {"Remote operation failed", 2};
    wire::Builder builder;
    require_ok(rpc::encode_return(builder.root(), value));
    auto bytes = take(builder.finish());
    auto reader = take(wire::Reader::parse(bytes));
    auto decoded = take(rpc::decode_return(reader.root()));
    require(decoded.kind == rpc::ReturnKind::exception);
    require(decoded.answer == 7 && decoded.release_parameter_caps);
    require(decoded.exception.reason == value.exception.reason);
    require(decoded.exception.type == 2);
}

void test_canceled() {
    rpc::Return value;
    value.answer = 19;
    value.kind = rpc::ReturnKind::canceled;
    wire::Builder builder;
    require_ok(rpc::encode_return(builder.root(), value));
    auto bytes = take(builder.finish());
    auto reader = take(wire::Reader::parse(bytes));
    auto decoded = take(rpc::decode_return(reader.root()));
    require(decoded.kind == rpc::ReturnKind::canceled);
    require(decoded.answer == 19 && decoded.release_parameter_caps);
    require(!decoded.no_finish_needed);
}

void test_malformed_union() {
    for (std::uint16_t tag : {std::uint16_t(3), std::uint16_t(4), std::uint16_t(65535)}) {
        wire::Builder builder;
        auto object = take(builder.root().init_struct({2, 1}));
        require_ok(object.set_scalar<std::uint16_t>(48, tag));
        auto bytes = take(builder.finish());
        auto reader = take(wire::Reader::parse(bytes));
        auto decoded = rpc::decode_return(reader.root());
        require(!decoded && decoded.error().kind == wire::ErrorCode::invalid_value);
    }
    wire::Builder builder;
    auto object = take(builder.root().init_struct({2, 1}));
    require_ok(object.set_scalar<std::uint16_t>(48, 1));
    auto arm = take(object.pointer(0));
    require_ok(arm.set_text("not an exception struct"));
    auto bytes = take(builder.finish());
    auto reader = take(wire::Reader::parse(bytes));
    require(!rpc::decode_return(reader.root()));
}

void test_invalid_encode() {
    wire::Builder builder;
    rpc::Return value;
    value.kind = static_cast<rpc::ReturnKind>(255);
    auto invalid = rpc::encode_return(builder.root(), value);
    require(!invalid && invalid.error().kind == wire::ErrorCode::invalid_value);
    value.kind = rpc::ReturnKind::results;
    value.no_finish_needed = true;
    value.results.content_is_capability = true;
    auto capability = rpc::encode_return(builder.root(), value);
    require(!capability && capability.error().kind == wire::ErrorCode::invalid_value);
    value.results.content_is_capability = false;
    value.results.capabilities.push_back({rpc::CapabilityKind::sender_hosted, 1, {}});
    auto table = rpc::encode_return(builder.root(), value);
    require(!table && table.error().kind == wire::ErrorCode::invalid_value);
}
}

int main() {
    test_results();
    test_exception();
    test_canceled();
    test_malformed_union();
    test_invalid_encode();
}
