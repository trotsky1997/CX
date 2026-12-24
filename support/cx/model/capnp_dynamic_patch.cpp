// SPDX-License-Identifier: Apache-2.0
#include "capnp_dynamic_patch.hpp"
#include "capnp_dynamic_union_selection.hpp"

namespace cx::model::capnp::dynamic {
namespace {
using detail::Value;

Error patch_error(ErrorCode code, std::string path, std::string message) {
    return Error{code, std::move(path), std::move(message)};
}

const schema::StructureLayout* find_structure(const schema::LayoutDocument& layout,
                                               std::string_view name) {
    for (const auto& item : layout.structures)
        if (item.name == name) return &item;
    return nullptr;
}

const schema::FieldLayout* find_field(const schema::StructureLayout& structure,
                                      std::string_view name) {
    for (const auto& item : structure.fields)
        if (item.name == name) return &item;
    return nullptr;
}

std::string path_member(std::string_view base, std::string_view key) {
    return detail::member_path(base, key);
}

// Locate and replace one leaf in the decoded owning JSON representation while
// checking each path component against the corresponding schema declaration.
Result<void> replace_at(Value& current, const schema::ResolvedType& type,
                        const schema::LayoutDocument& layout,
                        std::span<const PathElement> path, std::size_t depth,
                        const Value& replacement, std::string display_path,
                        std::size_t& visited, const Options& options) {
    if(depth>std::min(options.max_depth,options.wire.max_depth)||++visited>options.max_values)
        return std::unexpected(patch_error(ErrorCode::limit,display_path,"Patch path limit exceeded"));
    if (depth >= path.size()) {
        current = replacement;
        return {};
    }
    if (std::holds_alternative<std::string>(path[depth])) {
        const auto& field_name = std::get<std::string>(path[depth]);
        if (type.kind != schema::WireType::structure)
            return std::unexpected(patch_error(ErrorCode::type_mismatch, display_path,
                                               "A field name requires a structure"));
        const auto* structure = find_structure(layout, type.declaration);
        if (!structure)
            return std::unexpected(patch_error(ErrorCode::invalid_layout, display_path,
                                               "Structure declaration is missing from layout"));
        const auto* field = find_field(*structure, field_name);
        if (!field)
            return std::unexpected(patch_error(ErrorCode::unknown_field,
                path_member(display_path, field_name), "Unknown structure field"));
        if(std::holds_alternative<std::nullptr_t>(current.data)){
            // A null struct can be expanded without inventing a second default
            // evaluator: the normal writer/reader supplies every declared value.
            auto empty=detail::encode_value(Value{Value::Object{}},layout,structure->name,options);
            if(!empty)return std::unexpected(empty.error());
            auto decoded=decode(empty->bytes(),layout,structure->name,options);
            if(!decoded)return std::unexpected(decoded.error());
            detail::ImportState state{options};auto imported=detail::import_value(*decoded,state,depth);
            if(!imported)return std::unexpected(imported.error());
            current=std::move(*imported);
        }
        auto* object = std::get_if<Value::Object>(&current.data);
        if (!object)
            return std::unexpected(patch_error(ErrorCode::type_mismatch, display_path,
                                               "Decoded structure is not an object"));
        if(field->discriminant){
            auto selected=resolve_union_member(*structure,field_name,display_path);
            if(!selected)return std::unexpected(selected.error());
            std::erase_if(*object,[&](const auto& entry){
                const auto* member=find_field(*structure,entry.first);
                return member&&member->discriminant&&member->name!=field_name;
            });
        }
        Value* child = nullptr;
        for (auto& entry : *object) {
            if (entry.first == field_name) {
                if (child)
                    return std::unexpected(patch_error(ErrorCode::duplicate_field,
                        path_member(display_path, field_name), "Duplicate decoded field"));
                child = &entry.second;
            }
        }
        if(!child){
            auto value=detail::decode_default(field->type,field->default_value,layout,options,
                                               path_member(display_path,field_name),depth+1);
            if(!value)return std::unexpected(value.error());
            detail::ImportState state{options};state.path=path_member(display_path,field_name);
            auto imported=detail::import_value(*value,state,depth+1);
            if(!imported)return std::unexpected(imported.error());
            object->emplace_back(field_name,std::move(*imported));child=&object->back().second;
        }
        return replace_at(*child, field->type, layout, path, depth + 1,
                          replacement, path_member(display_path, field_name),
                          visited, options);
    }

    const auto index = std::get<std::size_t>(path[depth]);
    if (type.kind != schema::WireType::list || type.arguments.size() != 1)
        return std::unexpected(patch_error(ErrorCode::type_mismatch, display_path,
                                           "A list index requires a list"));
    auto* array = std::get_if<Value::Array>(&current.data);
    if (!array)
        return std::unexpected(patch_error(ErrorCode::type_mismatch, display_path,
                                           "Decoded list is not an array"));
    if (index >= array->size())
        return std::unexpected(patch_error(ErrorCode::out_of_range,
            detail::index_path(display_path, index), "List index is out of range"));
    return replace_at((*array)[index], type.arguments.front(), layout, path,
                      depth + 1, replacement,
                      detail::index_path(display_path, index), visited, options);
}
} // namespace

Result<::cx::Buffer> patch(::cx::Bytes message,
                           const schema::LayoutDocument& layout,
                           std::string_view root_name,
                           std::span<const PathElement> path,
                           const ::cx::json::value& replacement,
                           Options options) {
    if (path.empty())
        return std::unexpected(patch_error(ErrorCode::type_mismatch, "$",
                                           "Patch path must select a field or list element"));

    // Decode and re-encode into fresh storage. A failure at any stage leaves the
    // caller’s message untouched and exposes no partial output.
    auto owned = decode(message, layout, root_name, options);
    if (!owned) return std::unexpected(owned.error());

    detail::ImportState state{options};
    auto root = detail::import_value(*owned, state, 0);
    if (!root) return std::unexpected(root.error());
    detail::ImportState replacement_state{options};
    auto imported_replacement = detail::import_value(replacement, replacement_state, 0);
    if (!imported_replacement) return std::unexpected(imported_replacement.error());

    const schema::StructureLayout* structure = nullptr;
    for (const auto& item : layout.structures)
        if (item.name == root_name) { structure = &item; break; }
    if (!structure)
        return std::unexpected(patch_error(ErrorCode::unknown_root, "$",
                                           "Unknown root structure"));
    schema::ResolvedType root_type;
    root_type.kind = schema::WireType::structure;
    root_type.declaration = structure->name;
    std::size_t visited = 0;
    auto changed = replace_at(*root, root_type, layout, path, 0,
                              *imported_replacement, "$", visited, options);
    if (!changed) return std::unexpected(changed.error());
    return detail::encode_value(*root, layout, root_name, options);
}
} // namespace cx::model::capnp::dynamic
