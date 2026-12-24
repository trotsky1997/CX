// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_dynamic_path.hpp>

#include <stdexcept>
#include <utility>

namespace cx::model::capnp::dynamic {
namespace {
// The JSON value API exposes typed access through as<T>().
template<class T>
const T* get_if_type(const ::cx::json::value& value) {
    try {
        return &value.as<T>();
    } catch (const std::bad_variant_access&) {
        return nullptr;
    }
}
}

std::expected<::cx::json::value, PathError> query(
    ::cx::Bytes message, const schema::LayoutDocument& layout,
    std::string_view root_name, std::span<const PathElement> path,
    Options options) {
    if (path.size() > options.max_values)
        return std::unexpected(PathError{PathErrorCode::limit, 0});

    auto decoded = decode(message, layout, root_name, options);
    if (!decoded)
        return std::unexpected(PathError{PathErrorCode::decode_error, 0});

    const ::cx::json::value* current = &*decoded;
    for (std::size_t i = 0; i < path.size(); ++i) {
        if (get_if_type<std::nullptr_t>(*current))
            return std::unexpected(PathError{PathErrorCode::missing_value, i});

        if (const auto* name = std::get_if<std::string>(&path[i])) {
            const auto* object = get_if_type<::cx::json::object>(*current);
            if (!object)
                return std::unexpected(PathError{PathErrorCode::wrong_kind, i});
            const auto field = object->find(*name);
            if (field == object->end())
                return std::unexpected(PathError{PathErrorCode::unknown_field, i});
            current = &field->second;
        } else {
            const auto* array = get_if_type<::cx::json::array>(*current);
            if (!array)
                return std::unexpected(PathError{PathErrorCode::wrong_kind, i});
            const auto index = std::get<std::size_t>(path[i]);
            if (index >= array->size())
                return std::unexpected(PathError{PathErrorCode::out_of_range, i});
            current = &(*array)[index];
        }
    }
    return *current;
}

} // namespace cx::model::capnp::dynamic
