#pragma once
// SPDX-License-Identifier: Apache-2.0

#ifndef CX_HTTP_BUILDING_MODULE
#include "cx/core/prelude.hpp"
#endif

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cx::http {

struct Header {
    std::string name;
    std::string value;
};

enum class HeaderError {
    invalid_name,
    invalid_value,
    too_many_fields,
    too_many_bytes,
};

struct HeaderOptions {
    std::size_t max_fields = 128;
    std::size_t max_bytes = 65536;
};

class Headers {
public:
    explicit Headers(HeaderOptions options = {}) : options_(options) {}

    Result<void, HeaderError> append(std::string_view name, std::string_view value);
    Result<void, HeaderError> set(std::string_view name, std::string_view value);
    void erase(std::string_view name);

    std::optional<std::string_view> first(std::string_view name) const& noexcept;
    std::optional<std::string_view> first(std::string_view name) const&& = delete;
    std::vector<std::string_view> all(std::string_view name) const&;
    std::vector<std::string_view> all(std::string_view name) const&& = delete;
    std::span<const Header> entries() const& noexcept { return fields_; }
    std::span<const Header> entries() const&& = delete;
    std::size_t size() const noexcept { return fields_.size(); }

private:
    HeaderOptions options_;
    std::vector<Header> fields_;
    std::size_t bytes_ = 0;
};

} // namespace cx::http
