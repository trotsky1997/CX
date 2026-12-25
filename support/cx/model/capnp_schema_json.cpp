// SPDX-License-Identifier: Apache-2.0
#include "capnp_schema_json.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace cx::model::capnp::schema {
namespace {

using ::cx::json::array;
using ::cx::json::object;
using ::cx::json::value;

std::string id_string(std::uint64_t id) {
    constexpr char digits[] = "0123456789abcdef";
    std::string result(18, '0');
    result[1] = 'x';
    for (std::size_t i = 0; i < 16; ++i) {
        result[17 - i] = digits[id & 15];
        id >>= 4;
    }
    return result;
}

value optional_id(const std::optional<std::uint64_t>& id) {
    if (id) return id_string(*id);
    return nullptr;
}

value optional_text(const std::optional<std::string>& text) {
    if (text) return *text;
    return nullptr;
}

value location_json(const Location& location) {
    return object{{"offset", location.offset},
                  {"line", location.line},
                  {"column", location.column}};
}

value location_json(const interface_model::Location& location) {
    return object{{"offset", location.offset},
                  {"line", location.line},
                  {"column", location.column}};
}

template<class T, class Encode>
array encode_array(const std::vector<T>& items, Encode encode) {
    array result;
    result.reserve(items.size());
    for (const auto& item : items) result.emplace_back(encode(item));
    return result;
}

value type_json(const Type& type) {
    return object{{"name", type.name},
                  {"arguments", encode_array(type.arguments, type_json)}};
}

value interface_type_json(const interface_model::Type& type) {
    return object{{"name", type.name},
                  {"arguments", encode_array(type.arguments, interface_type_json)}};
}

value parameter_json(const interface_model::Parameter& parameter) {
    return object{{"name", parameter.name},
                  {"type", interface_type_json(parameter.type)},
                  {"location", location_json(parameter.location)}};
}

value method_json(const interface_model::Method& method) {
    return object{{"name", method.name},
                  {"ordinal", method.ordinal},
                  {"parameters", encode_array(method.parameters, parameter_json)},
                  {"results", encode_array(method.results, parameter_json)},
                  {"location", location_json(method.location)}};
}

value annotation_json(const AnnotationApplication& annotation) {
    return object{{"name", annotation.name},
                  {"expression", optional_text(annotation.expression)},
                  {"location", location_json(annotation.location)}};
}

value import_json(const Import& import) {
    return object{{"alias", import.alias},
                  {"path", import.path},
                  {"location", location_json(import.location)}};
}

const char* target_name(AnnotationTarget target) {
    switch (target) {
    case AnnotationTarget::file: return "file";
    case AnnotationTarget::structure: return "struct";
    case AnnotationTarget::field: return "field";
    case AnnotationTarget::enumeration: return "enum";
    case AnnotationTarget::enumerator: return "enumerator";
    case AnnotationTarget::interface_type: return "interface";
    }
    return "unknown";
}

value annotation_declaration_json(const AnnotationDeclaration& declaration) {
    return object{{"name", declaration.name},
                  {"id", id_string(declaration.id)},
                  {"targets", encode_array(declaration.targets, [](AnnotationTarget target) {
                      return value(target_name(target));
                  })},
                  {"valueType", type_json(declaration.value_type)},
                  {"location", location_json(declaration.location)}};
}

value enumerator_json(const Enumerator& enumerator) {
    return object{{"name", enumerator.name},
                  {"ordinal", enumerator.ordinal},
                  {"location", location_json(enumerator.location)},
                  {"annotations", encode_array(enumerator.annotations, annotation_json)}};
}

value field_json(const Field& field) {
    return object{{"name", field.name},
                  {"ordinal", field.ordinal},
                  {"type", type_json(field.type)},
                  {"defaultExpression", optional_text(field.default_expression)},
                  {"unionMember", field.union_member},
                  {"location", location_json(field.location)},
                  {"annotations", encode_array(field.annotations, annotation_json)}};
}

const char* kind_name(Kind kind) {
    switch (kind) {
    case Kind::structure: return "struct";
    case Kind::enumeration: return "enum";
    case Kind::interface_type: return "interface";
    }
    return "unknown";
}

value declaration_json(const Declaration& declaration) {
    object result{{"kind", kind_name(declaration.kind)},
                  {"name", declaration.name},
                  {"id", optional_id(declaration.id)},
                  {"genericParameters", encode_array(declaration.generic_parameters,
                      [](const std::string& parameter) { return value(parameter); })},
                  {"fields", encode_array(declaration.fields, field_json)},
                  {"enumerators", encode_array(declaration.enumerators, enumerator_json)},
                  {"nested", encode_array(declaration.nested, declaration_json)},
                  {"location", location_json(declaration.location)},
                  {"annotations", encode_array(declaration.annotations, annotation_json)}};
    if (declaration.kind == Kind::interface_type) {
        result.emplace("extends", encode_array(declaration.interface_extends,
            [](const std::string& name) { return value(name); }));
        result.emplace("methods", encode_array(declaration.interface_methods, method_json));
    }
    return result;
}

const char* evolution_kind_name(EvolutionKind kind) {
    switch (kind) {
    case EvolutionKind::declaration_added: return "declaration_added";
    case EvolutionKind::declaration_removed: return "declaration_removed";
    case EvolutionKind::declaration_kind_changed: return "declaration_kind_changed";
    case EvolutionKind::field_added: return "field_added";
    case EvolutionKind::field_removed: return "field_removed";
    case EvolutionKind::field_renamed: return "field_renamed";
    case EvolutionKind::field_ordinal_changed: return "field_ordinal_changed";
    case EvolutionKind::field_type_changed: return "field_type_changed";
    case EvolutionKind::field_default_changed: return "field_default_changed";
    case EvolutionKind::field_union_membership_changed: return "field_union_membership_changed";
    case EvolutionKind::enumerator_added: return "enumerator_added";
    case EvolutionKind::enumerator_removed: return "enumerator_removed";
    case EvolutionKind::enumerator_renamed: return "enumerator_renamed";
    case EvolutionKind::enumerator_ordinal_changed: return "enumerator_ordinal_changed";
    case EvolutionKind::declaration_id_changed: return "declaration_id_changed";
    case EvolutionKind::method_added: return "method_added";
    case EvolutionKind::method_removed: return "method_removed";
    case EvolutionKind::method_signature_changed: return "method_signature_changed";
    case EvolutionKind::generic_parameters_changed: return "generic_parameters_changed";
    case EvolutionKind::interface_bases_changed: return "interface_bases_changed";
    case EvolutionKind::annotation_declaration_added: return "annotation_declaration_added";
    case EvolutionKind::annotation_declaration_removed: return "annotation_declaration_removed";
    case EvolutionKind::annotation_declaration_changed: return "annotation_declaration_changed";
    case EvolutionKind::annotation_applications_changed: return "annotation_applications_changed";
    case EvolutionKind::file_id_changed: return "file_id_changed";
    case EvolutionKind::import_metadata_changed: return "import_metadata_changed";
    }
    return "unknown";
}

const char* compatibility_name(Compatibility compatibility) {
    switch (compatibility) {
    case Compatibility::compatible: return "compatible";
    case Compatibility::incompatible: return "incompatible";
    case Compatibility::unknown: return "unknown";
    }
    return "unknown";
}

value change_json(const EvolutionChange& change) {
    return object{{"kind", evolution_kind_name(change.kind)},
                  {"declaration", change.declaration},
                  {"subject", change.subject},
                  {"message", change.message},
                  {"compatibility", compatibility_name(change.compatibility)},
                  {"oldLocation", change.has_old_location ? location_json(change.old_location) : value(nullptr)},
                  {"newLocation", change.has_new_location ? location_json(change.new_location) : value(nullptr)}};
}

} // namespace

::cx::json::value schema_json(const Document& document) {
    return object{{"fileId", id_string(document.file_id)},
                  {"fileIdLocation", document.file_id_location ? location_json(*document.file_id_location) : value(nullptr)},
                  {"imports", encode_array(document.imports, import_json)},
                  {"declarations", encode_array(document.declarations, declaration_json)},
                  {"annotationDeclarations", encode_array(document.annotation_declarations,
                      annotation_declaration_json)},
                  {"annotations", encode_array(document.annotations, annotation_json)}};
}

std::string schema_json_text(const Document& document) {
    return ::cx::json::stringify(schema_json(document));
}

::cx::json::value evolution_json(const EvolutionReport& report) {
    return object{{"compatibility", compatibility_name(report.compatibility)},
                  {"changes", encode_array(report.changes, change_json)}};
}

std::string evolution_json_text(const EvolutionReport& report) {
    return ::cx::json::stringify(evolution_json(report));
}

std::expected<std::string, EvolutionSourceError> evolution_json_sources(
    std::string_view before, std::string_view after, ParseLimits limits) {
    auto old_document = parse(before, limits);
    if (!old_document)
        return std::unexpected(EvolutionSourceError{EvolutionSourceError::Side::before, old_document.error()});
    auto new_document = parse(after, limits);
    if (!new_document)
        return std::unexpected(EvolutionSourceError{EvolutionSourceError::Side::after, new_document.error()});
    return evolution_json_text(compare(*old_document, *new_document));
}

} // namespace cx::model::capnp::schema
