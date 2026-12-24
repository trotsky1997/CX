// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "binding.hpp"
#include "../model/capnp_dynamic_patch.hpp"
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cx::gpui {
// Owns its wire message, schema and observable text. UI-thread confined.
// Returned ModelBindings retain that entire owner, including its State.
class CapnpDataBinding {
public:
    enum class ErrorCode {
        disconnected, path_not_found, unsupported_field_type, invalid_text, dynamic_model_error
    };
    struct Error { ErrorCode code; std::string path, message; };
    using Result = std::expected<void, Error>;
    using PathElement = cx::model::capnp::dynamic::PathElement;
    CapnpDataBinding(cx::Bytes message, cx::model::capnp::schema::LayoutDocument layout,
                     std::string root, std::vector<PathElement> field_path);
    CapnpDataBinding(const CapnpDataBinding&) = delete;
    CapnpDataBinding& operator=(const CapnpDataBinding&) = delete;
    [[nodiscard]] State<std::string>& state() noexcept;
    [[nodiscard]] const State<std::string>& state() const noexcept;
    [[nodiscard]] ModelBinding<std::string> binding();
    [[nodiscard]] cx::Bytes message() const noexcept;
    [[nodiscard]] const std::string& root_name() const noexcept;
    [[nodiscard]] const std::vector<PathElement>& field_path() const noexcept;
    [[nodiscard]] std::string path_string() const;
    [[nodiscard]] const std::optional<Error>& initial_error() const noexcept;
    // Unknown newer-schema fields follow dynamic::patch's decode/re-encode contract.
    [[nodiscard]] Result edit(std::string_view text);
private:
    struct Owner;
    static std::expected<std::string,Error> patch(Owner&,std::string_view);
    std::shared_ptr<Owner> owner_;
};
}
