// SPDX-License-Identifier: Apache-2.0
#include "capnp_message_sequence.hpp"
#include <algorithm>

namespace cx::model::capnp::sequence_impl {
void MessageSequence::release_storage() {
    input_=::cx::Buffer{};
    frames_=impl::FrameDecoder{};
}
impl::Result<std::optional<::cx::Buffer>> MessageSequence::next() {
    if (failure_) return std::unexpected(*failure_);
    if (finished_) return std::optional<::cx::Buffer>{};
    auto fail = [&](impl::Error error) -> impl::Result<std::optional<::cx::Buffer>> {
        failure_ = error;
        release_storage();
        return std::unexpected(error);
    };
    for (;;) {
        auto decoded = frames_.next();
        if (!decoded) return fail(decoded.error());
        if (*decoded) {
            if (count_ >= max_messages_)
                return fail({impl::ErrorCode::limit,{},"Message sequence count exceeded"});
            ++count_;
            return std::move(*decoded);
        }
        if (offset_ == input_.size()) {
            auto end = frames_.finish_input();
            if (!end) return fail(end.error());
            auto final = frames_.next();
            if (!final) return fail(final.error());
            if (*final) {
                if (count_ >= max_messages_)
                    return fail({impl::ErrorCode::limit,{},"Message sequence count exceeded"});
                ++count_;
                return std::move(*final);
            }
            finished_ = true;
            release_storage();
            return std::optional<::cx::Buffer>{};
        }
        const auto amount = std::min({std::size_t{4096}, limits_.max_message_bytes,
                                     input_.size() - offset_});
        if (!amount) return fail({impl::ErrorCode::limit,{},"Message sequence byte limit is zero"});
        const ::cx::Bytes bytes = input_.bytes();
        auto fed = frames_.feed(bytes.subspan(offset_,amount));
        if (!fed) return fail(fed.error());
        offset_ += amount;
    }
}
}

