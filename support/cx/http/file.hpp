// SPDX-License-Identifier: Apache-2.0
#pragma once
#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/fs/ref.hpp>
#include <cx/http/exchange.hpp>
#include <cx/http/headers.hpp>
#include <concepts>
#include <cstddef>
#include <expected>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>
#endif

namespace cx::http {

// Explicit options for building an HTTP Response from a caller-selected
// fs::FileRef. Does not resolve routes or guess Content-Type from paths.
struct FileResponseOptions {
    unsigned status = 200;
    std::string reason = "OK";
    std::string content_type = "application/octet-stream";
    io::ReadOptions read{};
};

// Losslessly preserves the full filesystem content error or HTTP header error.
using FileResponseError = std::variant<fs::ContentError, HeaderError>;

namespace detail {

template <typename Buf>
[[nodiscard]] inline std::vector<std::byte> copy_owned_bytes(Buf&& buffer) {
    using BareBuf = std::remove_cvref_t<Buf>;
    if constexpr (std::same_as<BareBuf, std::vector<std::byte>>) {
        return std::vector<std::byte>(std::forward<Buf>(buffer));
    } else if constexpr (requires(const BareBuf& b) { b.bytes(); }) {
        const auto view = buffer.bytes();
        return std::vector<std::byte>(std::ranges::begin(view), std::ranges::end(view));
    } else if constexpr (std::ranges::input_range<const BareBuf> &&
                         std::same_as<std::ranges::range_value_t<const BareBuf>, std::byte>) {
        return std::vector<std::byte>(std::ranges::begin(buffer), std::ranges::end(buffer));
    } else if constexpr (requires(const BareBuf& b) { b.span(); }) {
        const auto view = buffer.span();
        return std::vector<std::byte>(std::ranges::begin(view), std::ranges::end(view));
    } else if constexpr (requires(const BareBuf& b) {
                             std::as_bytes(std::span(b.data(), b.size()));
                         }) {
        const auto view = std::as_bytes(std::span(buffer.data(), buffer.size()));
        return std::vector<std::byte>(view.begin(), view.end());
    } else {
        static_assert(!sizeof(BareBuf),
                      "cx::Buffer must expose bytes(), span(), data()/size(), or a std::byte range");
    }
}

template <typename Ret>
[[nodiscard]] inline Result<void, HeaderError> adapt_header_result(Ret&& ret) {
    if constexpr (requires {
                      static_cast<bool>(ret);
                      std::forward<Ret>(ret).error();
                  }) {
        if (!ret) {
            return std::unexpected(HeaderError(std::forward<Ret>(ret).error()));
        }
        return {};
    } else {
        static_assert(!sizeof(Ret), "Unsupported cx::http::Headers mutator return type");
    }
}

template <typename Fn>
[[nodiscard]] inline Result<void, HeaderError> call_header_mutator(Fn&& fn) {
    using Ret = std::invoke_result_t<Fn>;
    if constexpr (std::is_void_v<Ret>) {
        std::forward<Fn>(fn)();
        return {};
    } else {
        return adapt_header_result(std::forward<Fn>(fn)());
    }
}

template <typename H>
[[nodiscard]] inline Result<void, HeaderError>
set_header(H& headers, std::string_view name, std::string_view value) {
    if constexpr (requires { headers.set(name, value); }) {
        return call_header_mutator([&] { return headers.set(name, value); });
    } else if constexpr (requires { headers.append(name, value); }) {
        return call_header_mutator([&] { return headers.append(name, value); });
    } else if constexpr (requires { headers.add(name, value); }) {
        return call_header_mutator([&] { return headers.add(name, value); });
    } else if constexpr (requires { headers.set(std::string(name), std::string(value)); }) {
        return call_header_mutator(
            [&] { return headers.set(std::string(name), std::string(value)); });
    } else if constexpr (requires { headers.append(std::string(name), std::string(value)); }) {
        return call_header_mutator(
            [&] { return headers.append(std::string(name), std::string(value)); });
    } else if constexpr (requires { headers.add(std::string(name), std::string(value)); }) {
        return call_header_mutator(
            [&] { return headers.add(std::string(name), std::string(value)); });
    } else {
        static_assert(!sizeof(H),
                      "cx::http::Headers must expose set(), append(), or add()");
    }
}

} // namespace detail

// Reads bounded bytes from a caller-selected fs::FileRef into an owned
// HTTP Response with explicit Content-Type and coherent Content-Length.
[[nodiscard]] inline Result<Response, FileResponseError>
file_response(const fs::FileRef& file, FileResponseOptions options = {}) {
    auto content = file.bytes(options.read);
    if (!content) {
        return std::unexpected(FileResponseError(std::in_place_type<fs::ContentError>,
                                                 std::move(content.error())));
    }

    Response response;
    response.status = options.status;
    response.reason = std::move(options.reason);
    response.body = detail::copy_owned_bytes(std::move(*content));

    if (auto err = detail::set_header(response.headers, "Content-Type", options.content_type);
        !err) {
        return std::unexpected(
            FileResponseError(std::in_place_type<HeaderError>, std::move(err.error())));
    }

    const std::string content_length = std::to_string(response.body.size());
    if (auto err = detail::set_header(response.headers, "Content-Length", content_length);
        !err) {
        return std::unexpected(
            FileResponseError(std::in_place_type<HeaderError>, std::move(err.error())));
    }

    return response;
}

} // namespace cx::http
