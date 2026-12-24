// SPDX-License-Identifier: Apache-2.0
#include "editor_msvc_report_context.hpp"

namespace cx::editor {
namespace {

bool nonempty_string(const Json& value) {
    return value.is_string() && !value.get<string>().empty();
}

bool has_string(const Json& object, const char* key) {
    return object.is_object() && object.contains(key) && nonempty_string(object.at(key));
}

bool argument_array(const Json& value) {
    if (!value.is_array() || value.empty()) return false;
    for (const auto& arg : value)
        if (!arg.is_string()) return false;
    return true;
}

// The record owns the identity. A compile context owns the compiler inputs.
// Keep the recorded argv intact, including empty arguments and their order.
void append_context(Json& rows, const Json& record, const Json& context,
                    const Json& project, const char* profile_key) {
    if (!record.is_object() || !context.is_object()) return;
    if (!has_string(record, "target") || !has_string(record, profile_key) ||
        !has_string(record, "source")) return;
    const Json* project_id = &project;
    if (record.contains("project")) project_id = &record.at("project");
    if (!nonempty_string(*project_id)) return;

    const Json* compiler = &context;
    if (context.contains("compiler")) compiler = &context.at("compiler");
    if (!compiler->is_object()) return;
    const char* args_key = compiler->contains("arguments") ? "arguments" : "argv";
    if (!has_string(*compiler, "directory") ||
        !compiler->contains(args_key) || !argument_array(compiler->at(args_key))) return;
    const auto executable = has_string(*compiler, "executable") ? compiler->at("executable") : compiler->at(args_key).at(0);
    if (!nonempty_string(executable)) return;
    if (context.contains("complete") &&
        (!context.at("complete").is_boolean() || !context.at("complete").get<bool>())) return;

    Json normalized_compiler = {
        {"family", has_string(*compiler, "family") ? compiler->at("family") : Json("msvc")},
        {"executable", executable},
        {"directory", compiler->at("directory")},
        {"arguments", compiler->at(args_key)}
    };
    Json row = {
        {"kind", "native"}, {"project", *project_id},
        {"target", record.at("target")}, {"profile", record.at(profile_key)},
        {"source", record.at("source")}, {"compiler", normalized_compiler}
    };
    if (record.contains("cpp2Origin")) row["cpp2Origin"] = record.at("cpp2Origin");
    if (context.contains("cpp2Origin")) row["cpp2Origin"] = context.at("cpp2Origin");
    if (compiler->contains("cpp2Origin")) row["cpp2Origin"] = compiler->at("cpp2Origin");
    if (context.contains("generatedSource") && !row.contains("cpp2Origin"))
        row["cpp2Origin"] = {{"source", record.at("source")}, {"generated", context.at("generatedSource")}};
    rows.push_back(std::move(row));
}

void append_records(Json& rows, const Json& records, const Json& project,
                    const char* profile_key, bool editor) {
    if (!records.is_array()) return;
    for (const auto& record : records) {
        if (!record.is_object()) continue;
        if (editor) {
            if (!record.contains("compileContext")) continue;
            if (record.contains("supported") &&
                (!record.at("supported").is_boolean() || !record.at("supported").get<bool>())) continue;
            append_context(rows, record, record.at("compileContext"), project, profile_key);
        } else {
            append_context(rows, record, record, project, profile_key);
        }
    }
}

} // namespace

Json msvc_report_native_toolchain_rows(const Json& report) {
    Json rows = Json::array();
    if (!report.is_object() || !report.contains("format") ||
        !report.at("format").is_string()) return rows;
    const auto format = report.at("format").get<string>();
    const Json project = report.contains("project") ? report.at("project") : Json();
    if (format == "cx-msvc-editor-project-context/1") {
        if (report.contains("contexts"))
            append_records(rows, report.at("contexts"), project, "configuration", true);
    } else if (format == "cx-msvc-build/1" || format == "cx-msvc-check/1") {
        if (report.contains("editorCompileContexts"))
            return msvc_report_native_toolchain_rows(report.at("editorCompileContexts"));
        if (report.contains("actions"))
            append_records(rows, report.at("actions"), project, "profile", false);
    }
    return rows;
}

Json native_toolchain_context_query(const Json& params) {
    if(!params.is_object()||!params.contains("report")||!params.contains("identity")||
       !params.at("identity").is_object()) return {{"status","invalidRequest"}};
    const auto& identity=params.at("identity");
    for(const char* key:{"project","target","profile","source"})
        if(!has_string(identity,key)) return {{"status","invalidRequest"}};
    const NativeToolchainContextKey key{identity.at("project").get<string>(),identity.at("target").get<string>(),
        identity.at("profile").get<string>(),identity.at("source").get<string>()};
    auto rows=msvc_report_native_toolchain_rows(params.at("report"));
    auto selected=select_native_toolchain_context(rows,key);
    switch(selected.status) {
    case NativeToolchainSelectionStatus::selected: {
        const auto& context=*selected.context;
        Json result={{"status","selected"},{"identity",identity},
            {"compiler",{{"family",context.compiler_family},{"executable",u8(context.executable)},
                {"directory",u8(context.directory)},{"arguments",context.arguments}}}};
        if(context.cpp2_origin) result["cpp2Origin"]=*context.cpp2_origin;
        return result;
    }
    case NativeToolchainSelectionStatus::ambiguous:return {{"status","ambiguous"}};
    case NativeToolchainSelectionStatus::invalid_row:return {{"status","invalidRow"}};
    case NativeToolchainSelectionStatus::invalid_request:return {{"status","invalidRequest"}};
    case NativeToolchainSelectionStatus::not_found:return {{"status","notFound"}};
    }
    return {{"status","notFound"}};
}

} // namespace cx::editor
