// SPDX-License-Identifier: Apache-2.0
#include "editor_native_type_uses.hpp"
#include "editor_native_type_graph.hpp"
#include <cstddef>
#include <cstdint>
#include <set>

namespace cx::editor {
namespace {

bool matches_type(const Json& value, const Json& id) {
    return (value.is_string() || value.is_number_integer()) && value == id;
}

const Json* target_id(const Json& value) {
    if (value.is_string() || value.is_number_integer()) return &value;
    if (!value.is_object()) return nullptr;
    for (const char* key : {"typeId", "type"}) {
        if (!value.contains(key)) continue;
        const auto& target = value.at(key);
        if (target.is_string() || target.is_number_integer()) return &target;
    }
    return nullptr;
}

std::size_t result_limit(const Json& params) {
    constexpr std::size_t default_limit = 200;
    constexpr std::uint64_t maximum_limit = 1000;
    if (!params.contains("maxResults")) return default_limit;
    const auto& value = params.at("maxResults");
    if (!value.is_number_integer())
        throw RpcFault(-32602, "maxResults must be an integer between 0 and 1000");
    if (value.is_number_unsigned()) {
        const auto n = value.get<std::uint64_t>();
        if (n <= maximum_limit) return static_cast<std::size_t>(n);
    } else {
        const auto n = value.get<std::int64_t>();
        if (n >= 0 && static_cast<std::uint64_t>(n) <= maximum_limit)
            return static_cast<std::size_t>(n);
    }
    throw RpcFault(-32602, "maxResults must be an integer between 0 and 1000");
}

} // namespace

Json native_type_uses(const Session& session, const Json& params) {
    // The graph validates the root, resolves the material and checks its bindings.
    const auto graph = native_type_graph(session, params);
    const auto limit = result_limit(params);
    bool include_shapes = false;
    if (params.contains("includeShapeQueries")) {
        if (!params.at("includeShapeQueries").is_boolean())
            throw RpcFault(-32602, "includeShapeQueries must be boolean");
        include_shapes = params.at("includeShapeQueries").get<bool>();
    }
    bool include_conversions = false;
    if (params.contains("includeConversionDestinations")) {
        if (!params.at("includeConversionDestinations").is_boolean())
            throw RpcFault(-32602, "includeConversionDestinations must be boolean");
        include_conversions = params.at("includeConversionDestinations").get<bool>();
    }
    const auto& material_index = graph.at("compilerMaterial");
    const auto& report = native_type_graph_report(session, graph);
    const auto& id = params.at("typeId");
    Json matches = Json::array();
    std::size_t total = 0;

    const auto emit = [&](const char* table, const Json& row, std::size_t row_index,
                          const char* field, const Json& value,
                          const std::size_t* index = nullptr) {
        if (!matches_type(value, id)) return;
        ++total;
        if (matches.size() >= limit) return;
        Json match{{"table", table}, {"rowIndex", row_index}, {"record", row},
                   {"field", field}, {"typeId", value}};
        if (index) match["index"] = *index;
        matches.push_back(std::move(match));
    };

    const auto scan = [&](const char* table, bool type_table) {
        if (!report.contains(table)) return;
        const auto& rows = report.at(table);
        if (!rows.is_array()) throw RpcFault(-32602, "CXC fact table must be an array");
        for (std::size_t r = 0; r < rows.size(); ++r) {
            const auto& row = rows.at(r);
            if (!row.is_object()) continue;
            if (type_table) {
                for (const char* field : {"element", "owner"}) {
                    if (!row.contains(field)) continue;
                    const auto& value = row.at(field);
                    if (value.is_object()) {
                        for (const char* key : {"type", "typeId"})
                            if (value.contains(key)) emit(table, row, r, field, value.at(key));
                    } else emit(table, row, r, field, value);
                }
                if (row.contains("parameters") && row.at("parameters").is_array()) {
                    const auto& parameters = row.at("parameters");
                    for (std::size_t i = 0; i < parameters.size(); ++i) {
                        const auto& parameter = parameters.at(i);
                        if (parameter.is_object()) {
                            for (const char* key : {"type", "typeId"})
                                if (parameter.contains(key))
                                    emit(table, row, r, "parameters", parameter.at(key), &i);
                        } else emit(table, row, r, "parameters", parameter, &i);
                    }
                }
                for (const char* field : {"alias", "aliasOf", "underlying", "underlyingType",
                                          "pointee", "qualified", "unqualified"}) {
                    if (!row.contains(field)) continue;
                    const auto* target = target_id(row.at(field));
                    if (target && *target != 0) emit(table, row, r, field, *target);
                }
                continue;
            }
            for (const char* field : {"type", "computed", "declared", "expected"})
                if (row.contains(field)) emit(table, row, r, field, row.at(field));
            if (!row.contains("callContext") || !row.at("callContext").is_object()) continue;
            const auto& call = row.at("callContext");
            if (call.contains("returnType"))
                emit(table, row, r, "callContext.returnType", call.at("returnType"));
            if (call.contains("parameters") && call.at("parameters").is_array()) {
                const auto& parameters = call.at("parameters");
                for (std::size_t i = 0; i < parameters.size(); ++i) {
                    const auto& parameter = parameters.at(i);
                    if (parameter.is_object() && parameter.contains("type"))
                        emit(table, row, r, "callContext.parameters.type", parameter.at("type"), &i);
                }
            }
        }
    };
    scan("types", true);
    scan("entities", false);
    scan("occurrences", false);
    scan("observations", false);
    Json shape_coverage;
    if (include_shapes) {
        shape_coverage = {{"present",report.contains("typeShapeQueries")},
                          {"rowsPresent",false},{"rowsAvailable",false},
                          {"compatibilityInferred",false}};
        if (report.contains("typeShapeQueries") && report.at("typeShapeQueries").is_object()) {
            const auto& shape = report.at("typeShapeQueries");
            for (const char* field : {"requested","device","status"})
                if (shape.contains(field)) shape_coverage[field] = shape.at(field);
            shape_coverage["rowsPresent"] = shape.contains("rows");
            shape_coverage["rowsAvailable"] = shape.contains("rows") && shape.at("rows").is_array();
            if (shape.value("status",Json{}) == "computed" && shape_coverage.at("rowsAvailable") == true) {
                std::set<Json> explicit_types;
                for (const auto& type : report.at("types"))
                    if (type.is_object() && type.contains("id") && type.at("id").is_number_integer() &&
                        type.at("id") > 0) explicit_types.insert(type.at("id"));
                const auto& rows = shape.at("rows");
                for (std::size_t r = 0; r < rows.size(); ++r) {
                    const auto& row = rows.at(r);
                    if (!row.is_object() || !row.contains("sourceTypeId") || !row.contains("targetTypeId") ||
                        !row.at("sourceTypeId").is_number_integer() || !row.at("targetTypeId").is_number_integer() ||
                        !explicit_types.contains(row.at("sourceTypeId")) || !explicit_types.contains(row.at("targetTypeId"))) continue;
                    // Keep both explicit endpoint uses, even when the same
                    // type owns both. Do not interpret reported equality.
                    emit("typeShapeQueries.rows", row, r, "sourceTypeId", row.at("sourceTypeId"));
                    emit("typeShapeQueries.rows", row, r, "targetTypeId", row.at("targetTypeId"));
                }
            }
        }
    }
    // This is a raw, report-local destination reference, independent of
    // the normalized forward conversion query. Preserve all original row
    // bytes/point or extent and never invent a conversion source or verdict.
    // Append opt-in references after existing scans to retain prior ordering.
    if (include_conversions && report.contains("observations")) {
        const auto& rows = report.at("observations");
        for (std::size_t r = 0; r < rows.size(); ++r) {
            const auto& row = rows.at(r);
            if (!row.is_object() || !row.contains("conversion") || !row.at("conversion").is_object()) continue;
            const auto& conversion = row.at("conversion");
            if (!conversion.contains("kind") || !conversion.at("kind").is_string() ||
                conversion.at("kind").get_ref<const string&>().empty() ||
                !conversion.contains("destination") || !conversion.at("destination").is_number_integer() ||
                conversion.at("destination") <= 0) continue;
            // native_type_graph already validated this selected type ID in
            // this report. An unresolved reference cannot match that root.
            emit("observations", row, r, "conversion.destination", conversion.at("destination"));
        }
    }
    const bool truncated = total > matches.size();
    Json result{{"kind","cx.native-type-uses/1"},{"status",total?"available":"not-found"},{"snapshot", session.snapshot}, {"compilerMaterial", material_index},
                {"typeId", id}, {"matches", std::move(matches)},
                {"total", total}, {"truncated", truncated}};
    if (include_shapes) result["shapeQueryCoverage"] = std::move(shape_coverage);
    for (const char* field : {"compileUnit", "reportUnit", "primaryUri"})
        if (graph.contains(field)) result[field] = graph.at(field);
    return result;
}

} // namespace cx::editor
