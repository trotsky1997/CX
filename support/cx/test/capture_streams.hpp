// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <ios>
#include <mutex>
#include <streambuf>
#include <string>

namespace cx::test {

struct StreamCaptureResult {
    std::string stdout_bytes;
    std::string stderr_bytes;
    bool stdout_truncated = false;
    bool stderr_truncated = false;
};

namespace detail {

class BoundedCaptureBuffer final : public std::streambuf {
    std::size_t limit_;
    std::string bytes_;
    bool truncated_ = false;
    std::mutex mutex_;

protected:
    std::streamsize xsputn(const char* data, std::streamsize count) override;
    int_type overflow(int_type ch = traits_type::eof()) override;
    int sync() override;

public:
    explicit BoundedCaptureBuffer(std::size_t limit) : limit_(limit) {}
    bool truncated() const noexcept { return truncated_; }
    std::string take_bytes() noexcept;
};

} // namespace detail

// Redirects the C++ standard output streams during one synchronous serial case.
// cerr and clog share the stderr buffer. Limits are independent byte counts.
// The caller must ensure no other threads use these global streams during capture.
// A second active capture is rejected with std::logic_error.
class StreamCapture final {
    detail::BoundedCaptureBuffer stdout_buffer_;
    detail::BoundedCaptureBuffer stderr_buffer_;
    std::streambuf* old_cout_ = nullptr;
    std::streambuf* old_cerr_ = nullptr;
    std::streambuf* old_clog_ = nullptr;
    std::ios::iostate out_state_{}, err_state_{}, log_state_{};
    bool active_ = false;

    void restore() noexcept;

public:
    explicit StreamCapture(std::size_t stdout_limit = 65536,
                           std::size_t stderr_limit = 65536);
    ~StreamCapture() noexcept;
    StreamCapture(const StreamCapture&) = delete;
    StreamCapture& operator=(const StreamCapture&) = delete;
    StreamCapture(StreamCapture&&) = delete;
    StreamCapture& operator=(StreamCapture&&) = delete;

    // Restore the original buffers and transfer the captured bytes to the caller.
    // May be called once. Destruction also restores the buffers if still active.
    [[nodiscard]] StreamCaptureResult finish();
};

} // namespace cx::test
