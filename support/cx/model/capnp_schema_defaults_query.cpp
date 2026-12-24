// SPDX-License-Identifier: Apache-2.0
#include "capnp_schema_defaults_query.hpp"

#include <cstdint>
#include <optional>
#include <unordered_set>
#include <utility>
#include <vector>

namespace cx::model::capnp::schema {
namespace {

std::expected<const StructureLayout*, DefaultQueryErrorCode> find_structure(
    const LayoutDocument& layout,
    std::string_view name,
    DefaultQueryErrorCode missing_code,
    DefaultQueryErrorCode ambiguous_code) {
    const StructureLayout* match = nullptr;
    for (const auto& structure : layout.structures) {
        if (structure.name == name) {
            if (match != nullptr) {
                return std::unexpected(ambiguous_code);
            }
            match = &structure;
        }
    }
    if (match == nullptr) {
        return std::unexpected(missing_code);
    }
    return match;
}

std::expected<const FieldLayout*, DefaultQueryErrorCode> find_field(
    const StructureLayout& structure,
    std::string_view name) {
    const FieldLayout* match = nullptr;
    for (const auto& field : structure.fields) {
        if (field.name == name) {
            if (match != nullptr) {
                return std::unexpected(DefaultQueryErrorCode::ambiguous_field);
            }
            match = &field;
        }
    }
    if (match == nullptr) {
        return std::unexpected(DefaultQueryErrorCode::unknown_field);
    }
    return match;
}

std::expected<std::uint16_t, DefaultQueryErrorCode> inspect_struct_override(
    const StructureLayout& structure,
    const DefaultValue& override_val) {
    if (override_val.names.size() != override_val.elements.size()) {
        return std::unexpected(DefaultQueryErrorCode::invalid_default);
    }

    std::unordered_set<std::string_view> seen_names;
    seen_names.reserve(override_val.names.size());
    std::optional<std::uint16_t> selected_discriminant;

    for (const auto& name : override_val.names) {
        if (!seen_names.insert(name).second) {
            return std::unexpected(DefaultQueryErrorCode::invalid_default);
        }
        auto field_res = find_field(structure, name);
        if (!field_res) {
            return std::unexpected(DefaultQueryErrorCode::invalid_default);
        }
        const FieldLayout* field = *field_res;
        if (field->discriminant.has_value()) {
            if (selected_discriminant.has_value()) {
                return std::unexpected(DefaultQueryErrorCode::invalid_default);
            }
            selected_discriminant = *field->discriminant;
        }
    }

    return selected_discriminant.value_or(0);
}

const DefaultValue* find_override_element(
    const DefaultValue& override_val,
    std::string_view field_name) {
    for (std::size_t idx = 0; idx < override_val.names.size(); ++idx) {
        if (override_val.names[idx] == field_name) {
            return &override_val.elements[idx];
        }
    }
    return nullptr;
}

} // namespace

std::expected<::cx::json::value, DefaultQueryError> query_default(
    const LayoutDocument& layout,
    std::string_view root_name,
    std::span<const std::string_view> path,
    DefaultQueryOptions options) {
    auto root_res = find_structure(
        layout,
        root_name,
        DefaultQueryErrorCode::unknown_root,
        DefaultQueryErrorCode::ambiguous_root);
    if (!root_res) {
        return std::unexpected(DefaultQueryError{root_res.error(), 0});
    }
    if (path.empty()) {
        return std::unexpected(DefaultQueryError{DefaultQueryErrorCode::empty_path, 0});
    }
    if (path.size() > options.max_depth) {
        return std::unexpected(
            DefaultQueryError{DefaultQueryErrorCode::depth_limit, options.max_depth});
    }

    const StructureLayout* current_struct = *root_res;
    const DefaultValue* parent_default = nullptr;
    std::string json_path = "$";

    for (std::size_t i = 0; i < path.size(); ++i) {
        const std::string_view segment = path[i];
        json_path.push_back('.');
        json_path.append(segment);

        std::uint16_t active_discriminant = 0;
        if (parent_default != nullptr) {
            auto active_res = inspect_struct_override(*current_struct, *parent_default);
            if (!active_res) {
                return std::unexpected(DefaultQueryError{active_res.error(), i});
            }
            active_discriminant = *active_res;
        }

        auto field_res = find_field(*current_struct, segment);
        if (!field_res) {
            return std::unexpected(DefaultQueryError{field_res.error(), i});
        }
        const FieldLayout* field = *field_res;

        if (field->discriminant.has_value()) {
            if (options.union_policy == UnionDefaultPolicy::reject_union) {
                return std::unexpected(
                    DefaultQueryError{DefaultQueryErrorCode::union_field_disallowed, i});
            }
            if (*field->discriminant != active_discriminant) {
                return std::unexpected(
                    DefaultQueryError{DefaultQueryErrorCode::inactive_union_field, i});
            }
        }

        const DefaultValue* effective_default = &field->default_value;
        if (parent_default != nullptr) {
            if (const DefaultValue* overridden = find_override_element(*parent_default, segment)) {
                effective_default = overridden;
            }
        }

        if (i + 1 < path.size()) {
            if (options.nested_policy == NestedDefaultPolicy::disallow_nested) {
                return std::unexpected(
                    DefaultQueryError{DefaultQueryErrorCode::nested_disallowed, i + 1});
            }
            if (field->type.kind != WireType::structure) {
                return std::unexpected(
                    DefaultQueryError{DefaultQueryErrorCode::not_a_structure, i});
            }
            if (options.nested_policy == NestedDefaultPolicy::require_explicit_parent &&
                !effective_default->explicit_value) {
                return std::unexpected(
                    DefaultQueryError{DefaultQueryErrorCode::absent_explicit_default, i});
            }

            auto next_struct = find_structure(
                layout,
                field->type.declaration,
                DefaultQueryErrorCode::unknown_declaration,
                DefaultQueryErrorCode::ambiguous_declaration);
            if (!next_struct) {
                return std::unexpected(DefaultQueryError{next_struct.error(), i});
            }

            current_struct = *next_struct;
            // Struct default literals retain target schema defaults for omitted fields rather
            // than merging with an enclosing field's default.
            parent_default = effective_default->explicit_value ? effective_default : nullptr;
            continue;
        }

        if (!effective_default->explicit_value &&
            options.absent_default == AbsentDefaultPolicy::error) {
            return std::unexpected(
                DefaultQueryError{DefaultQueryErrorCode::absent_explicit_default, i});
        }

        auto decoded = ::cx::model::capnp::dynamic::detail::decode_default(
            field->type,
            *effective_default,
            layout,
            options.decode_options,
            std::move(json_path),
            i);
        if (!decoded) {
            return std::unexpected(DefaultQueryError{DefaultQueryErrorCode::decode_error, i});
        }
        return std::move(*decoded);
    }

    return std::unexpected(DefaultQueryError{DefaultQueryErrorCode::empty_path, 0});
}

std::expected<::cx::json::value, DefaultQueryError> query_default(
    const LayoutDocument& layout,
    std::string_view root_name,
    std::span<const std::string> path,
    DefaultQueryOptions options) {
    std::vector<std::string_view> views;
    views.reserve(path.size());
    for (const auto& segment : path) {
        views.emplace_back(segment);
    }
    return query_default(layout, root_name, std::span<const std::string_view>{views}, options);
}

std::expected<::cx::json::value, DefaultQueryError> query_default(
    const LayoutDocument& layout,
    std::string_view root_name,
    std::initializer_list<std::string_view> path,
    DefaultQueryOptions options) {
    return query_default(
        layout,
        root_name,
        std::span<const std::string_view>{path.begin(), path.size()},
        options);
}

} // namespace cx::model::capnp::schema
