#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "owned_text.hpp"
#include "stream.hpp"

#include <span>

namespace cx::io {

// Write the validated UTF-8 bytes unchanged, including interior NUL. Like
// write_all, the endpoint borrows each span only until write_some returns.
// No allocation, transcoding, newline, flush, close, or hidden retry is added.
template <class Writer>
    requires requires(Writer &writer) { write_all(writer, Bytes{}); }
[[nodiscard]] auto write_text(Writer &writer, TextView source)
    -> decltype(write_all(writer, Bytes{})) {
    const auto utf8 = source.utf8();
    return write_all(writer, std::as_bytes(std::span<const char>(utf8)));
}

// A temporary Text owner is safe for this synchronous call: the reference
// keeps it alive through the call, and neither helper nor endpoint may retain
// a borrowed span. Lvalue owners remain alive and unmodified until return.
template <class Writer>
    requires requires(Writer &writer) { write_all(writer, Bytes{}); }
[[nodiscard]] auto write_text(Writer &writer, const Text &source)
    -> decltype(write_all(writer, Bytes{})) {
    const auto utf8 = source.utf8();
    return write_all(writer, std::as_bytes(std::span<const char>(utf8)));
}

} // namespace cx::io
