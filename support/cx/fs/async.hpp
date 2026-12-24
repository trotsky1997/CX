#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_FS_BUILDING_MODULE
#include <cx/async/executor.hpp>
#include <cx/core/path.hpp>
#include <cx/core/read.hpp>
#include <cx/core/result.hpp>
#include <cx/fs/ref.hpp>

#include <future>
#include <memory>
#include <stop_token>
#include <utility>
#endif

namespace cx::fs {

namespace detail {

// Moves FileRef into a shared_ptr owner so queued Executor::Job closures remain
// copyable even if FileRef is noncopyable and never borrow caller storage.
template <class Op>
[[nodiscard]] inline auto submit_read(cx::async::Executor& executor, FileRef file,
                                      io::ReadOptions options, Op op) {
    auto owner = std::make_shared<const FileRef>(std::move(file));
    return executor.try_submit(
        [owner = std::move(owner), options, op = std::move(op)](std::stop_token) {
            return op(*owner, options);
        });
}

} // namespace detail

// Submits a bounded whole-file binary read on executor, owning FileRef and
// ReadOptions through scheduling. Blocking worker limitation: FileRef::bytes
// blocks the worker thread for open/read/close and cannot be cancelled before
// start or mid-I/O via stop_token. Executor must outlive submission and be
// shut down / destroyed only from a non-worker thread.
[[nodiscard]] inline Result<std::future<Result<Buffer, ContentError>>, cx::async::ExecutorError>
read_bytes(cx::async::Executor& executor, FileRef file, io::ReadOptions options = {}) {
    return detail::submit_read(
        executor, std::move(file), options,
        [](const FileRef& target, io::ReadOptions read_options) {
            return target.bytes(read_options);
        });
}

// Overload adopting/copying an already checked Path into an owned FileRef.
[[nodiscard]] inline Result<std::future<Result<Buffer, ContentError>>, cx::async::ExecutorError>
read_bytes(cx::async::Executor& executor, Path path, io::ReadOptions options = {}) {
    return read_bytes(executor, FileRef(std::move(path)), options);
}

// Submits a bounded whole-file UTF-8 text read on executor, owning FileRef and
// ReadOptions through scheduling. Shares the same blocking-worker, no-cancel,
// and non-worker Executor shutdown/destruction constraints as read_bytes.
[[nodiscard]] inline Result<std::future<Result<Text, ContentError>>, cx::async::ExecutorError>
read_text(cx::async::Executor& executor, FileRef file, io::ReadOptions options = {}) {
    return detail::submit_read(
        executor, std::move(file), options,
        [](const FileRef& target, io::ReadOptions read_options) {
            return target.text(read_options);
        });
}

// Overload adopting/copying an already checked Path into an owned FileRef.
[[nodiscard]] inline Result<std::future<Result<Text, ContentError>>, cx::async::ExecutorError>
read_text(cx::async::Executor& executor, Path path, io::ReadOptions options = {}) {
    return read_text(executor, FileRef(std::move(path)), options);
}

} // namespace cx::fs
