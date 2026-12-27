// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <string_view>
namespace cx::codec_detail {
// Exactly the existing unbase64 trailing-pad rule; the caller still
// checks length, alphabet, canonical low bits and output limit.
constexpr unsigned base64_padding(std::string_view text) noexcept {
    return text.ends_with("==") ? 2 : text.ends_with("=") ? 1 : 0;
}
}
