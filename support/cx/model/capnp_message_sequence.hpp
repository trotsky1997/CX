// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "capnp.hpp"

namespace cx::model::capnp::sequence_impl {
class MessageSequence {
    ::cx::Buffer input_;
    impl::FrameDecoder frames_;
    impl::Limits limits_;
    std::size_t offset_ = 0, count_ = 0, max_messages_;
    bool finished_ = false;
    std::optional<impl::Error> failure_;
    void release_storage();
public:
    explicit MessageSequence(::cx::Buffer input, bool packed = false,
        impl::Limits limits = {}, std::size_t max_messages = 10000)
        : input_(std::move(input)), frames_(packed,limits), limits_(limits), max_messages_(max_messages) {}
    impl::Result<std::optional<::cx::Buffer>> next();
    std::size_t count() const noexcept { return count_; }
    // Logical retained input and frame bytes, not allocator capacity.
    std::size_t retained_bytes() const noexcept {return input_.size()+frames_.buffered_bytes();}
};
}
#ifndef CX_MODEL_CAPNP_SEQUENCE_BUILDING_MODULE
namespace cx::model::capnp { using sequence_impl::MessageSequence; }
#endif

