// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/model/capnp_schema.hpp>
#include <cx/json_profile.hpp>
#include <iomanip>
#include <sstream>
#include <utility>

namespace cx::capnp_cli_schema_projection {
namespace schema = model::capnp::schema;
using Json = nlohmann::json;

inline std::string hex_id(std::uint64_t id) {
    std::ostringstream text;
    text << "0x" << std::hex << id;
    return text.str();
}

template<class Location>
inline Json location(const Location& value) {
    return {{"offset", value.offset}, {"line", value.line}, {"column", value.column}};
}

template<class Type>
inline Json type_info(const Type& type) {
    Json children = Json::array();
    for (const auto& arg : type.arguments) children.push_back(type_info(arg));
    return {{"name", type.name}, {"arguments", children}};
}

inline const char* annotation_target(schema::AnnotationTarget target) {
    switch(target) {
    case schema::AnnotationTarget::file: return "file";
    case schema::AnnotationTarget::structure: return "struct";
    case schema::AnnotationTarget::field: return "field";
    case schema::AnnotationTarget::enumeration: return "enum";
    case schema::AnnotationTarget::enumerator: return "enumerant";
    case schema::AnnotationTarget::interface_type: return "interface";
    }
    return "unknown";
}
inline Json annotation_applications(const std::vector<schema::AnnotationApplication>& applications) {
    Json result=Json::array();
    for(const auto& annotation:applications) {
        Json value{{"name",annotation.name},{"location",location(annotation.location)}};
        if(annotation.expression) value["expression"]=*annotation.expression;
        result.push_back(std::move(value));
    }
    return result;
}

inline Json declaration_info(const schema::Declaration& value) {
    Json fields = Json::array(), enumerators = Json::array(), nested = Json::array();
    for (const auto& field : value.fields) {
        Json row{{"name", field.name}, {"ordinal", field.ordinal}, {"type", type_info(field.type)},
                 {"unionMember", field.union_member}, {"location", location(field.location)}};
        if (field.default_expression) row["default"] = *field.default_expression;
        if (!field.annotations.empty()) row["annotations"]=annotation_applications(field.annotations);
        fields.push_back(std::move(row));
    }
    for (const auto& entry : value.enumerators)
        enumerators.push_back({{"name", entry.name}, {"ordinal", entry.ordinal},
                               {"location", location(entry.location)},{"annotations",annotation_applications(entry.annotations)}});
    for (const auto& child : value.nested) nested.push_back(declaration_info(child));
    Json result{{"kind", value.kind == schema::Kind::structure ? "struct" :
                                 value.kind == schema::Kind::enumeration ? "enum" : "interface"},
                {"name", value.name}, {"location", location(value.location)},
                {"fields", fields}, {"enumerators", enumerators}, {"nested", nested}, {"annotations",annotation_applications(value.annotations)}};
    if (value.id) result["id"] = hex_id(*value.id);
    if (!value.generic_parameters.empty()) result["genericParameters"]=value.generic_parameters;
    if (value.kind == schema::Kind::interface_type) {
        result["extends"] = value.interface_extends;
        auto parameters = [](const auto& entries) {
            Json rows = Json::array();
            for (const auto& parameter : entries)
                rows.push_back({{"name", parameter.name}, {"type", type_info(parameter.type)},
                                {"location", location(parameter.location)}});
            return rows;
        };
        Json methods = Json::array();
        for (const auto& method : value.interface_methods)
            methods.push_back({{"name", method.name}, {"ordinal", method.ordinal},
                {"parameters", parameters(method.parameters)}, {"results", parameters(method.results)},
                {"location", location(method.location)}});
        result["methods"] = std::move(methods);
    }
    return result;
}

inline Json document_info(const schema::Document& document) {
    Json declarations = Json::array(), imports = Json::array();
    for (const auto& item : document.declarations) declarations.push_back(declaration_info(item));
    for (const auto& item : document.imports)
        imports.push_back({{"alias", item.alias}, {"path", item.path},
                           {"location", location(item.location)}});
    Json annotations=Json::array();
    for(const auto& item:document.annotation_declarations) {
        Json targets=Json::array();
        for(const auto target:item.targets) targets.push_back(annotation_target(target));
        annotations.push_back({{"name",item.name},{"id",hex_id(item.id)},{"targets",targets},
            {"type",type_info(item.value_type)},{"location",location(item.location)}});
    }
    return {{"format", "cx-capnp-schema/1"}, {"fileId", hex_id(document.file_id)},
            {"declarations", declarations}, {"imports", imports},
            {"annotations",annotation_applications(document.annotations)},{"annotationDeclarations",annotations}};
}

} // namespace cx::capnp_cli_schema_projection
