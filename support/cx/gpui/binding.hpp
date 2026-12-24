#pragma once

#include "state.hpp"

#include <expected>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace cx::gpui {

template <typename T>
class ModelBinding {
public:
    using DecodeResult = std::expected<T, std::string>;
    using EncodeResult = std::expected<std::string, std::string>;
    using Decoder = std::function<DecodeResult(std::string_view)>;
    using Encoder = std::function<EncodeResult(const T&)>;

    ModelBinding(State<T>& state, Decoder decoder, Encoder encoder)
        : state_(&state), decoder_(std::move(decoder)), encoder_(std::move(encoder)) {}

    ModelBinding(State<T>& state, Decoder decoder, Encoder encoder, std::shared_ptr<void> owner)
        : state_(&state), decoder_(std::move(decoder)), encoder_(std::move(encoder)), owner_(std::move(owner)) {}

    [[nodiscard]] DecodeResult load(std::string_view encoded) {
        if (!state_) return std::unexpected("model binding is disconnected");
        if (!decoder_) return std::unexpected("model binding has no decoder");
        auto decoded = decoder_(encoded);
        if (!decoded) return std::unexpected(decoded.error());
        state_->set(*decoded);
        return decoded;
    }

    [[nodiscard]] EncodeResult save() const {
        if (!state_) return std::unexpected("model binding is disconnected");
        if (!encoder_) return std::unexpected("model binding has no encoder");
        return encoder_(state_->get());
    }

    [[nodiscard]] auto subscribe(std::function<void(const T&)> observer) {
        return state_->subscribe(std::move(observer));
    }

private:
    State<T>* state_;
    Decoder decoder_;
    Encoder encoder_;
    std::shared_ptr<void> owner_;
};

} // namespace cx::gpui
