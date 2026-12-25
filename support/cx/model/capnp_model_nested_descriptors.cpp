// SPDX-License-Identifier: Apache-2.0
#include "capnp_model_nested_descriptors.hpp"

#include "capnp_schema_emit.hpp"

#include <algorithm>
#include <set>
#include <utility>

namespace cx::model::capnp::schema {
namespace {

bool valid_identifier(std::string_view value) {
    if (value.empty()) return false;
    const auto first = static_cast<unsigned char>(value.front());
    if (!((first >= 'A' && first <= 'Z') || (first >= 'a' && first <= 'z') || first == '_'))
        return false;
    for (unsigned char c : value)
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == '_')) return false;
    return true;
}

void validate_type(const Type& type, const std::set<std::string>& names,
                   std::vector<Error>& errors, std::size_t depth = 0) {
    if (depth > 64) {
        errors.push_back({{}, "nested type depth exceeds 64"});
        return;
    }
    if (type.name.empty()) {
        errors.push_back({{}, "empty declared wire type"});
        return;
    }
    static const std::set<std::string> primitives{
        "Void", "Bool", "Int8", "Int16", "Int32", "Int64", "UInt8", "UInt16",
        "UInt32", "UInt64", "Float32", "Float64", "Text", "Data"};
    if (type.name == "List") {
        if (type.arguments.size() != 1)
            errors.push_back({{}, "List type requires exactly one element type"});
    } else if (primitives.contains(type.name)) {
        if (!type.arguments.empty()) errors.push_back({{}, "primitive wire type cannot have arguments"});
    } else if (!names.contains(type.name)) {
        errors.push_back({{}, "unknown nested type: " + type.name});
    } else if (!type.arguments.empty()) {
        errors.push_back({{}, "named wire type cannot have arguments"});
    }
    for (const auto& argument : type.arguments)
        validate_type(argument, names, errors, depth + 1);
}

} // namespace

std::expected<NestedDescriptorBinding, NestedDescriptorError>
bind_nested_descriptor_schema(std::string_view file_name, std::uint64_t file_id,
                              const std::vector<NestedDescriptorModel>& models,
                              const std::vector<NestedDescriptorEnum>& enumerations) {
    NestedDescriptorError report;
    if(file_name.empty()||file_name.find('\0')!=std::string_view::npos||file_name.find_first_of("\r\n")!=std::string_view::npos)
        report.errors.push_back({{},"invalid schema diagnostic file name"});
    if (!file_id) report.errors.push_back({{}, "file ID must be nonzero"});
    if (models.empty()) report.errors.push_back({{}, "at least one structure is required"});

    std::set<std::string> names;
    for (const auto& model : models) {
        if (!valid_identifier(model.name)) report.errors.push_back({{}, "invalid structure name: " + model.name});
        if (!names.insert(model.name).second) report.errors.push_back({{}, "duplicate structure name: " + model.name});
    }
    for (const auto& enumeration : enumerations) {
        if (!valid_identifier(enumeration.name))
            report.errors.push_back({{}, "invalid enumeration name: " + enumeration.name});
        if (!names.insert(enumeration.name).second)
            report.errors.push_back({{}, "duplicate declaration name: " + enumeration.name});
        if (enumeration.enumerators.empty())
            report.errors.push_back({{}, "enumeration requires an ordinal-zero enumerator: " + enumeration.name});
        std::set<std::string> member_names;
        std::set<std::uint16_t> member_ordinals;
        for (const auto& member : enumeration.enumerators) {
            const auto context = enumeration.name + "." + member.name + ": ";
            if (!valid_identifier(member.name)) report.errors.push_back({{}, context + "invalid enumerator name"});
            if (!member_names.insert(member.name).second)
                report.errors.push_back({{}, context + "duplicate enumerator name"});
            if (!member_ordinals.insert(member.ordinal).second)
                report.errors.push_back({{}, context + "duplicate enumerator ordinal"});
            if (static_cast<std::size_t>(member.ordinal) >= enumeration.enumerators.size())
                report.errors.push_back({{}, context + "enumerator ordinal outside consecutive range starting at zero"});
        }
    }
    for (const auto& model : models) {
        std::set<std::string> field_names;
        std::set<std::uint16_t> field_ordinals;
        for (const auto& field : model.fields) {
            const auto context = model.name + "." + field.name + ": ";
            auto issue = [&](std::string message) {
                report.errors.push_back({{}, context + std::move(message)});
            };
            if (!valid_identifier(field.name)) issue("invalid field name");
            if (!field_names.insert(field.name).second) issue("duplicate field name");
            if (!field_ordinals.insert(field.ordinal).second)
                issue("duplicate field ordinal " + std::to_string(field.ordinal));
            if (static_cast<std::size_t>(field.ordinal) >= model.fields.size())
                issue("field ordinal outside consecutive range starting at zero: " + std::to_string(field.ordinal));
            const auto first_type_error = report.errors.size();
            validate_type(field.type, names, report.errors);
            for (std::size_t i = first_type_error; i < report.errors.size(); ++i)
                report.errors[i].message = context + report.errors[i].message;
        }
    }
    if (!report.errors.empty()){
        for(auto& error:report.errors)error.message=std::string(file_name)+": "+error.message;
        return std::unexpected(std::move(report));
    }

    Document document;
    document.file_id = file_id;
    for (const auto& enumeration : enumerations) {
        Declaration declaration;
        declaration.kind = Kind::enumeration;
        declaration.name = enumeration.name;
        for (const auto& member : enumeration.enumerators)
            declaration.enumerators.push_back(Enumerator{member.name, member.ordinal, {}, {}});
        document.declarations.push_back(std::move(declaration));
    }
    for (const auto& model : models) {
        Declaration declaration;
        declaration.kind = Kind::structure;
        declaration.name = model.name;
        for (const auto& descriptor : model.fields) {
            Field field;
            field.name = descriptor.name;
            field.ordinal = descriptor.ordinal;
            field.type = descriptor.type;
            field.default_expression = descriptor.default_expression;
            field.union_member = descriptor.union_member;
            declaration.fields.push_back(std::move(field));
        }
        document.declarations.push_back(std::move(declaration));
    }
    auto emitted = emit(document);
    if (!emitted){auto error=emitted.error();error.message=std::string(file_name)+": "+error.message;return std::unexpected(NestedDescriptorError{{std::move(error)}});}
    auto layout=layout_document(document);
    if(!layout){auto error=layout.error();error.message=std::string(file_name)+": "+error.message;return std::unexpected(NestedDescriptorError{{std::move(error)}});}
    return NestedDescriptorBinding{std::move(document),std::move(*layout)};
}

std::expected<Document, NestedDescriptorError>
describe_nested_descriptor_schema(std::string_view file_name, std::uint64_t file_id,
                                  const std::vector<NestedDescriptorModel>& models,
                              const std::vector<NestedDescriptorEnum>& enumerations) {
    auto binding=bind_nested_descriptor_schema(file_name,file_id,models,enumerations);
    if(!binding)return std::unexpected(std::move(binding.error()));
    return std::move(binding->document);
}

std::expected<std::string,NestedDescriptorError> emit_nested_descriptor_schema(
    std::string_view file_name,std::uint64_t file_id,const std::vector<NestedDescriptorModel>& models,
                              const std::vector<NestedDescriptorEnum>& enumerations){
    auto document=describe_nested_descriptor_schema(file_name,file_id,models,enumerations);
    if(!document)return std::unexpected(std::move(document.error()));
    auto result=emit(*document);
    if(!result)return std::unexpected(NestedDescriptorError{{result.error()}});
    return std::move(*result);
}

} // namespace cx::model::capnp::schema
