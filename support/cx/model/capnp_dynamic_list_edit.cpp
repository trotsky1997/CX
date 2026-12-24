// SPDX-License-Identifier: Apache-2.0
#include "capnp_dynamic_list_edit.hpp"

#include <iterator>
#include <type_traits>
#include <utility>
#include <variant>

namespace cx::model::capnp::dynamic {
namespace {

enum class Edit { insert, replace, erase };

Error edit_error(ErrorCode code, std::string path, std::string message) {
    return Error{code, std::move(path), std::move(message)};
}

const schema::StructureLayout* structure_named(
    const schema::LayoutDocument& layout, std::string_view name) {
    for (const auto& structure : layout.structures)
        if (structure.name == name) return &structure;
    return nullptr;
}

Result<void> require_list(const schema::LayoutDocument& layout,
                          std::string_view root_name,
                          std::span<const PathElement> path,
                          const Options& options) {
    const auto* root = structure_named(layout, root_name);
    if (!root)
        return std::unexpected(edit_error(ErrorCode::invalid_layout, "$",
                                         "Root structure is missing from layout"));
    if (path.size() > options.max_depth || path.size() > options.wire.max_depth ||
        path.size() > options.max_values)
        return std::unexpected(edit_error(ErrorCode::limit, "$", "List path limit exceeded"));

    const schema::ResolvedType* type = nullptr;
    std::string display = "$";
    for (const auto& part : path) {
        if (const auto* name = std::get_if<std::string>(&part)) {
            const schema::StructureLayout* structure = root;
            if (type) {
                if (type->kind != schema::WireType::structure)
                    return std::unexpected(edit_error(ErrorCode::type_mismatch, display,
                                                     "A field name requires a structure"));
                structure = structure_named(layout, type->declaration);
                if (!structure)
                    return std::unexpected(edit_error(ErrorCode::invalid_layout, display,
                                                     "Structure declaration is missing"));
            }
            const schema::FieldLayout* field = nullptr;
            for (const auto& candidate : structure->fields)
                if (candidate.name == *name) { field = &candidate; break; }
            display = detail::member_path(display, *name);
            if (!field)
                return std::unexpected(edit_error(ErrorCode::unknown_field, display,
                                                 "Unknown structure field"));
            type = &field->type;
        } else {
            const auto index = std::get<std::size_t>(part);
            if (!type || type->kind != schema::WireType::list || type->arguments.size() != 1)
                return std::unexpected(edit_error(ErrorCode::type_mismatch, display,
                                                 "A list index requires a list"));
            display = detail::index_path(display, index);
            type = &type->arguments.front();
        }
    }
    if (!type || type->kind != schema::WireType::list || type->arguments.size() != 1)
        return std::unexpected(edit_error(ErrorCode::type_mismatch, display,
                                         "Path must select a list field or list element"));
    return {};
}

// Visit the owning JSON representation, keeping the edit confined to the
// decoded value. The encoder in patch validates the complete replacement.
template<class Json, class Visitor>
decltype(auto) visit_json(Json& value, Visitor&& visitor) {
    if constexpr (requires { value.data; })
        return std::visit(std::forward<Visitor>(visitor), value.data);
    else
        return std::visit(std::forward<Visitor>(visitor), value);
}

Result<void> edit_array(::cx::json::value& list, Edit edit, std::size_t index,
                        const ::cx::json::value* value) {
    return visit_json(list, [&](auto& item) -> Result<void> {
        using T = std::remove_cvref_t<decltype(item)>;
        if constexpr (requires { typename T::value_type; }) {
            if constexpr (std::is_same_v<typename T::value_type, ::cx::json::value> &&
                          requires { item.begin(); item.insert(item.begin(), *value); item.erase(item.begin()); }) {
                const auto size = item.size();
                if (index > size || (edit != Edit::insert && index == size))
                    return std::unexpected(edit_error(ErrorCode::out_of_range,
                        detail::index_path("$", index), "List index is out of range"));
                auto pos = item.begin();
                std::advance(pos, static_cast<typename std::iterator_traits<decltype(pos)>::difference_type>(index));
                if (edit == Edit::insert) item.insert(pos, *value);
                else if (edit == Edit::replace) *pos = *value;
                else item.erase(pos);
                return {};
            }
        }
        return std::unexpected(edit_error(ErrorCode::type_mismatch, "$",
                                         "Decoded list is not an array"));
    });
}

Result<::cx::Buffer> edit_list(::cx::Bytes message,
    const schema::LayoutDocument& layout, std::string_view root_name,
    std::span<const PathElement> path, std::size_t index, Edit edit,
    const ::cx::json::value* value, Options options) {
    auto valid = require_list(layout, root_name, path, options);
    if (!valid) return std::unexpected(valid.error());
    auto list = decode_path(message, layout, root_name, path, options);
    if (!list) return std::unexpected(list.error());
    auto changed = edit_array(*list, edit, index, value);
    if (!changed) return std::unexpected(changed.error());
    return patch(message, layout, root_name, path, *list, options);
}

} // namespace

Result<::cx::Buffer> list_insert(::cx::Bytes message,
    const schema::LayoutDocument& layout, std::string_view root_name,
    std::span<const PathElement> path, std::size_t index,
    const ::cx::json::value& value, Options options) {
    return edit_list(message, layout, root_name, path, index, Edit::insert, &value, options);
}

Result<::cx::Buffer> list_replace(::cx::Bytes message,
    const schema::LayoutDocument& layout, std::string_view root_name,
    std::span<const PathElement> path, std::size_t index,
    const ::cx::json::value& value, Options options) {
    return edit_list(message, layout, root_name, path, index, Edit::replace, &value, options);
}

Result<::cx::Buffer> list_erase(::cx::Bytes message,
    const schema::LayoutDocument& layout, std::string_view root_name,
    std::span<const PathElement> path, std::size_t index, Options options) {
    return edit_list(message, layout, root_name, path, index, Edit::erase, nullptr, options);
}

} // namespace cx::model::capnp::dynamic
