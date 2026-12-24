// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_wire_control.hpp>

#include <cstdlib>
#include <cstdint>
#include <limits>

namespace {
namespace rpc = cx::model::capnp::rpc::standard;
namespace wire = cx::model::capnp::impl;

void require(bool condition) {
    if (!condition) std::abort();
}

template<class T>
T take(wire::Result<T> result) {
    require(result.has_value());
    return std::move(*result);
}

void check(wire::Result<void> result) {
    require(result.has_value());
}

template<class T>
void expect_error(const wire::Result<T>& result, wire::ErrorCode code) {
    require(!result.has_value());
    require(result.error().kind == code);
}

void bootstrap_roundtrips() {
    for (auto id : {std::uint32_t{0}, std::uint32_t{17}, std::numeric_limits<std::uint32_t>::max()}) {
        wire::Builder builder;
        check(rpc::encode_bootstrap(builder.root(), rpc::Bootstrap{id}));
        auto bytes = take(builder.finish());
        auto reader = take(wire::Reader::parse(bytes));
        auto object = take(reader.root().as_struct());
        require(object.layout() == wire::StructLayout{1, 1});
        require(object.pointer(0).is_null());
        require(take(rpc::decode_bootstrap(reader.root())).question == id);
    }
}

void bootstrap_deprecated_field() {
    wire::Builder builder;
    auto object = take(builder.root().init_struct({1, 1}));
    auto field = take(object.pointer(0));
    check(field.set_text("legacy"));
    auto bytes = take(builder.finish());
    auto reader = take(wire::Reader::parse(bytes));
    expect_error(rpc::decode_bootstrap(reader.root()), wire::ErrorCode::invalid_value);
}

void finish_roundtrips() {
    for (bool release : {false, true}) {
        for (bool early : {false, true}) {
            wire::Builder builder;
            check(rpc::encode_finish(builder.root(), rpc::Finish{0xfedcba98u, release, early}));
            auto bytes = take(builder.finish());
            auto reader = take(wire::Reader::parse(bytes));
            auto object = take(reader.root().as_struct());
            require(object.layout() == wire::StructLayout{1, 0});
            require(take(object.scalar<bool>(32)) == !release);
            require(take(object.scalar<bool>(33)) == !early);
            auto value = take(rpc::decode_finish(reader.root()));
            require(value.question == 0xfedcba98u);
            require(value.release_result_caps == release);
            require(value.early_cancellation_workaround == early);
        }
    }
}

void finish_older_layouts() {
    for (std::uint16_t words : {std::uint16_t{0}, std::uint16_t{1}}) {
        wire::Builder builder;
        auto object = take(builder.root().init_struct({words, 0}));
        if (words != 0) check(object.set_scalar<std::uint32_t>(0, 42));
        auto bytes = take(builder.finish());
        auto reader = take(wire::Reader::parse(bytes));
        auto value = take(rpc::decode_finish(reader.root()));
        require(value.question == (words ? 42u : 0u));
        require(value.release_result_caps);
        require(value.early_cancellation_workaround);
    }
}

void release_roundtrips() {
    for (auto count : {std::uint32_t{1}, std::uint32_t{123}, std::numeric_limits<std::uint32_t>::max()}) {
        wire::Builder builder;
        check(rpc::encode_release(builder.root(), rpc::Release{0xffffffffu, count}));
        auto bytes = take(builder.finish());
        auto reader = take(wire::Reader::parse(bytes));
        auto object = take(reader.root().as_struct());
        require(object.layout() == wire::StructLayout{1, 0});
        require(take(object.scalar<std::uint32_t>(0)) == 0xffffffffu);
        require(take(object.scalar<std::uint32_t>(32)) == count);
        auto value = take(rpc::decode_release(reader.root()));
        require(value.id == 0xffffffffu && value.reference_count == count);
    }
}

void release_rejects_zero() {
    wire::Builder builder;
    expect_error(rpc::encode_release(builder.root(), rpc::Release{7, 0}), wire::ErrorCode::invalid_value);
    auto object = take(builder.root().init_struct({1, 0}));
    check(object.set_scalar<std::uint32_t>(0, 7));
    auto bytes = take(builder.finish());
    auto reader = take(wire::Reader::parse(bytes));
    expect_error(rpc::decode_release(reader.root()), wire::ErrorCode::invalid_value);
}

void wrong_pointer_kind() {
    wire::Builder builder;
    check(builder.root().set_text("list"));
    auto bytes = take(builder.finish());
    auto reader = take(wire::Reader::parse(bytes));
    require(!rpc::decode_bootstrap(reader.root()).has_value());
    require(!rpc::decode_finish(reader.root()).has_value());
    require(!rpc::decode_release(reader.root()).has_value());
}

} // namespace

int main() {
    bootstrap_roundtrips();
    bootstrap_deprecated_field();
    finish_roundtrips();
    finish_older_layouts();
    release_roundtrips();
    release_rejects_zero();
    wrong_pointer_kind();
}
