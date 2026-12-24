#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_APP_BUILDING_MODULE
#include <cx/app/capture.hpp>
#include <cx/async/executor.hpp>
#include <cx/core/result.hpp>

#include <concepts>
#include <expected>
#include <future>
#include <stop_token>
#include <system_error>
#include <utility>
#endif

namespace cx::app {

using CaptureFuture = std::future<Result<CapturedProcess, CaptureError>>;
using CaptureSubmitResult = Result<CaptureFuture, cx::async::ExecutorError>;

namespace detail {

// Accepts std::stop_token or an external public CancelToken exposing a
// const boolean cancellation query without requiring a concrete header edge.
template <class Token>
concept CancelToken = std::move_constructible<Token> && (
    requires(const Token &token) {
        { token.stop_requested() } -> std::convertible_to<bool>;
    } || requires(const Token &token) {
        { token.is_cancelled() } -> std::convertible_to<bool>;
    } || requires(const Token &token) {
        { token.is_canceled() } -> std::convertible_to<bool>;
    } || requires(const Token &token) {
        { token.cancelled() } -> std::convertible_to<bool>;
    } || requires(const Token &token) {
        { token.canceled() } -> std::convertible_to<bool>;
    });

template <CancelToken Token>
[[nodiscard]] inline bool is_cancel_requested(const Token &token) {
    if constexpr (requires { { token.stop_requested() } -> std::convertible_to<bool>; }) {
        return static_cast<bool>(token.stop_requested());
    } else if constexpr (requires { { token.is_cancelled() } -> std::convertible_to<bool>; }) {
        return static_cast<bool>(token.is_cancelled());
    } else if constexpr (requires { { token.is_canceled() } -> std::convertible_to<bool>; }) {
        return static_cast<bool>(token.is_canceled());
    } else if constexpr (requires { { token.cancelled() } -> std::convertible_to<bool>; }) {
        return static_cast<bool>(token.cancelled());
    } else {
        return static_cast<bool>(token.canceled());
    }
}

} // namespace detail

// Returns true when CaptureError reports pre-start job cancellation.
[[nodiscard]] inline bool is_capture_cancelled(const CaptureError &error) noexcept {
    return error.stage() == CaptureStage::validate &&
           error.native_error() == std::make_error_code(std::errc::operation_canceled);
}

// Builds an executor-compatible callable that owns command, options, and
// cancel_token by value. Cancellation is checked before run_capture starts;
// already-blocking run_capture calls cannot be interrupted.
template <detail::CancelToken Token>
[[nodiscard]] inline auto make_capture_job(ProcessCommand command,
                                           CaptureOptions options,
                                           Token cancel_token) {
    return [command = std::move(command),
            options,
            cancel_token = std::move(cancel_token)](
               std::stop_token executor_stop) -> Result<CapturedProcess, CaptureError> {
        if (executor_stop.stop_requested() ||
            detail::is_cancel_requested(cancel_token)) {
            return std::unexpected(CaptureError(
                CaptureStage::validate,
                std::make_error_code(std::errc::operation_canceled)));
        }
        return run_capture(command, options);
    };
}

// Overload using default CaptureOptions with a caller-supplied cancel token.
template <detail::CancelToken Token>
[[nodiscard]] inline auto make_capture_job(ProcessCommand command,
                                           Token cancel_token) {
    return make_capture_job(std::move(command),
                            CaptureOptions{},
                            std::move(cancel_token));
}

// Overload relying solely on the Executor's std::stop_token.
[[nodiscard]] inline auto make_capture_job(ProcessCommand command,
                                           CaptureOptions options = {}) {
    return make_capture_job(std::move(command), options, std::stop_token{});
}

// Schedules run_capture on executor via Executor::try_submit, transferring
// ownership of command, options, and cancel_token into the queued job.
// Lifetime: executor must outlive submitted jobs and must not be destroyed or
// shut down from a worker thread.
template <detail::CancelToken Token>
[[nodiscard]] inline CaptureSubmitResult try_submit_capture(
    cx::async::Executor &executor,
    ProcessCommand command,
    CaptureOptions options,
    Token cancel_token) {
    return executor.try_submit(make_capture_job(
        std::move(command), options, std::move(cancel_token)));
}

// Schedules run_capture with default CaptureOptions and an external cancel token.
template <detail::CancelToken Token>
[[nodiscard]] inline CaptureSubmitResult try_submit_capture(
    cx::async::Executor &executor,
    ProcessCommand command,
    Token cancel_token) {
    return try_submit_capture(
        executor, std::move(command), CaptureOptions{}, std::move(cancel_token));
}

// Schedules run_capture on executor relying on Executor::request_stop() for
// pre-start cancellation.
[[nodiscard]] inline CaptureSubmitResult try_submit_capture(
    cx::async::Executor &executor,
    ProcessCommand command,
    CaptureOptions options = {}) {
    return executor.try_submit(make_capture_job(std::move(command), options));
}

} // namespace cx::app
