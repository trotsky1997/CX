#pragma once
// SPDX-License-Identifier: Apache-2.0

#ifndef CX_NET_BUILDING_MODULE
#include "cx/async/executor.hpp"
#include "cx/core/prelude.hpp"
#include "cx/net/endpoint.hpp"
#include "cx/net/error.hpp"
#include "cx/net/resolve.hpp"
#include "cx/net/tcp.hpp"
#include <concepts>
#include <cstdint>
#include <expected>
#include <future>
#include <memory>
#include <stop_token>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#endif

namespace cx::net {

namespace detail {

[[nodiscard]] inline auto submit_resolve_owned(cx::async::Executor& executor,
                                               std::shared_ptr<std::string> owned_host,
                                               std::uint16_t port, ResolveOptions options)
    -> cx::Result<std::future<cx::Result<ResolveReport, ResolveError>>, cx::async::ExecutorError> {
    return executor.try_submit(
        [owned_host = std::move(owned_host), port, options = std::move(options)](std::stop_token)
            -> cx::Result<ResolveReport, ResolveError> {
            auto checked = cx::TextView::check(*owned_host);
            if constexpr (std::same_as<std::remove_cvref_t<decltype(checked)>, cx::TextView>) {
                return cx::net::resolve(checked, port, options);
            } else {
                if (!checked) {
                    return std::unexpected(ResolveError{ResolveErrorCode::invalid_host, 0});
                }
                return cx::net::resolve(*checked, port, options);
            }
        });
}

} // namespace detail

/// Submits synchronous DNS resolution for an owned copy of `host` onto `executor`.
[[nodiscard]] inline auto submit_resolve(cx::async::Executor& executor, cx::TextView host,
                                         std::uint16_t port, ResolveOptions options = {})
    -> cx::Result<std::future<cx::Result<ResolveReport, ResolveError>>, cx::async::ExecutorError> {
    return detail::submit_resolve_owned(
        executor, std::make_shared<std::string>(host.utf8()), port, std::move(options));
}

/// Submits synchronous DNS resolution for an owned copy of `host` onto `executor`,
/// validating UTF-8 inside the worker job via `cx::TextView::check`.
template<class Host>
    requires (!std::convertible_to<Host&&, cx::TextView> &&
              (std::convertible_to<Host&&, std::string_view> ||
               requires(const std::remove_cvref_t<Host>& h) {
                   { h.utf8() } -> std::convertible_to<std::string_view>;
               }))
[[nodiscard]] inline auto submit_resolve(cx::async::Executor& executor, Host&& host,
                                         std::uint16_t port, ResolveOptions options = {})
    -> cx::Result<std::future<cx::Result<ResolveReport, ResolveError>>, cx::async::ExecutorError> {
    if constexpr (std::same_as<Host, std::string>) {
        return detail::submit_resolve_owned(
            executor, std::make_shared<std::string>(std::move(host)), port, std::move(options));
    } else if constexpr (std::convertible_to<Host&&, std::string_view>) {
        std::string_view sv;
        if constexpr (std::is_pointer_v<std::remove_cvref_t<Host>>) {
            if (host != nullptr) {
                sv = host;
            }
        } else {
            sv = host;
        }
        return detail::submit_resolve_owned(
            executor, std::make_shared<std::string>(sv), port, std::move(options));
    } else {
        std::string_view sv = host.utf8();
        return detail::submit_resolve_owned(
            executor, std::make_shared<std::string>(sv), port, std::move(options));
    }
}

/// Submits synchronous TCP connect to `endpoint` onto `executor`.
[[nodiscard]] inline auto submit_connect(cx::async::Executor& executor, Endpoint endpoint)
    -> cx::Result<std::future<cx::Result<TcpStream, NetError>>, cx::async::ExecutorError> {
    return executor.try_submit(
        [endpoint = std::move(endpoint)](std::stop_token) -> cx::Result<TcpStream, NetError> {
            return cx::net::connect(endpoint);
        });
}

} // namespace cx::net
