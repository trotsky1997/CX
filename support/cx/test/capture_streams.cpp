// SPDX-License-Identifier: Apache-2.0
#include <cx/test/capture_streams.hpp>

#include <atomic>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <utility>

namespace cx::test {
namespace {
std::atomic_flag capture_owned = ATOMIC_FLAG_INIT;
}

std::streamsize detail::BoundedCaptureBuffer::xsputn(const char* data, std::streamsize count) {
    if (count <= 0) return 0;
    std::lock_guard lock(mutex_);
    const auto available = limit_ - bytes_.size();
    // Compare without narrowing a potentially larger streamsize to size_t.
    const auto requested = static_cast<std::uintmax_t>(count);
    const auto retained = requested > available ? available : static_cast<std::size_t>(requested);
    if (retained != 0) bytes_.append(data, retained);
    if (requested > retained) truncated_ = true;
    // Discarded bytes still count as consumed so the ostream stays usable.
    return count;
}

detail::BoundedCaptureBuffer::int_type detail::BoundedCaptureBuffer::overflow(int_type ch) {
    if (traits_type::eq_int_type(ch, traits_type::eof())) return traits_type::not_eof(ch);
    std::lock_guard lock(mutex_);
    if (bytes_.size() < limit_) bytes_.push_back(traits_type::to_char_type(ch));
    else truncated_ = true;
    return traits_type::not_eof(ch);
}

int detail::BoundedCaptureBuffer::sync() { return 0; }

std::string detail::BoundedCaptureBuffer::take_bytes() noexcept {
    return std::move(bytes_);
}

StreamCapture::StreamCapture(std::size_t stdout_limit, std::size_t stderr_limit)
    : stdout_buffer_(stdout_limit), stderr_buffer_(stderr_limit) {
    if (capture_owned.test_and_set(std::memory_order_acquire))
        throw std::logic_error("a stream capture is already active");

    old_cout_ = std::cout.rdbuf();
    old_cerr_ = std::cerr.rdbuf();
    old_clog_ = std::clog.rdbuf();
    out_state_ = std::cout.rdstate();
    err_state_ = std::cerr.rdstate();
    log_state_ = std::clog.rdstate();
    active_ = true;
    try {
        std::cout.rdbuf(&stdout_buffer_);
        std::cerr.rdbuf(&stderr_buffer_);
        std::clog.rdbuf(&stderr_buffer_);
    } catch (...) {
        restore();
        throw;
    }
}

void StreamCapture::restore() noexcept {
    if (!active_) return;
    // A previously null buffer can cause rdbuf to throw when badbit is in the
    // exception mask. The buffer has already been installed in that case.
    try { std::cout.rdbuf(old_cout_); } catch (...) {}
    try { std::cerr.rdbuf(old_cerr_); } catch (...) {}
    try { std::clog.rdbuf(old_clog_); } catch (...) {}
    // rdbuf() clears the error bits. Restore the state that belonged to
    // the caller, not failures produced by the captured case.
    try { std::cout.clear(out_state_); } catch (...) {}
    try { std::cerr.clear(err_state_); } catch (...) {}
    try { std::clog.clear(log_state_); } catch (...) {}
    active_ = false;
    capture_owned.clear(std::memory_order_release);
}

StreamCapture::~StreamCapture() noexcept { restore(); }

StreamCaptureResult StreamCapture::finish() {
    if (!active_) throw std::logic_error("stream capture is already finished");
    restore();
    const bool out_truncated = stdout_buffer_.truncated();
    const bool err_truncated = stderr_buffer_.truncated();
    return {stdout_buffer_.take_bytes(), stderr_buffer_.take_bytes(), out_truncated, err_truncated};
}

} // namespace cx::test
