// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer.hpp>

#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {
using cx::analyzer::Json;

int fail(const std::string& code, const std::string& message) {
    const Json error = {{"error", {{"code", code}, {"message", message}}}};
    std::cerr << error.dump(2) << '\n';
    return 1;
}

bool is_function_type(const Json& type) {
    if (!type.is_object() || !type.contains("id") || type.at("id").is_null())
        return false;

    if (type.contains("typeKindName") && type.at("typeKindName") == "function")
        return true;

    return (type.contains("typeKind") && type.at("typeKind") == 10) ||
           (type.contains("kind") && type.at("kind") == 10);
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2 || !argv[1] || !*argv[1])
        return fail("usage", "analyzer-installed <lowir-or-editor-facts.json>");

    try {
        const std::filesystem::path report_path(argv[1]);
        std::ifstream input(report_path, std::ios::binary);
        if (!input)
            return fail("report-open-failed", "Cannot open the supplied report");

        const Json report = Json::parse(input);
        if (input.bad())
            return fail("report-read-failed", "Cannot read the supplied report");

        if (!report.is_object())
            return fail("invalid-report", "Report must be a JSON object");

        constexpr std::uint64_t snapshot = 7;
        const std::string material = "material-1";
        Json request = {{"snapshot", snapshot}, {"materialId", material}};

        if (report.contains("interproceduralEffects") &&
            report.at("interproceduralEffects").is_object()) {
            const auto& effects = report.at("interproceduralEffects");
            if (!effects.contains("functions") || !effects.at("functions").is_array() ||
                effects.at("functions").empty())
                return fail("no-functions", "Report contains no interprocedural effects functions");

            const auto& first = effects.at("functions").at(0);
            if (!first.is_object() || !first.contains("symbol") || first.at("symbol").is_null())
                return fail("missing-symbol", "First function has no symbol");

            request["kind"] = "ctuEffects";
            request["symbol"] = first.at("symbol");
            request["linkEdges"] = Json::array();
        } else {
            const bool semantic =
                (report.contains("schema") && report.at("schema") == "cxc.editor-facts.v1") ||
                (report.contains("format") && report.at("format") == "cxc.editor-facts.v1");
            if (!semantic)
                return fail("missing-effects", "Report has no interprocedural effects object or supported semantic format");
            if (!report.contains("types") || !report.at("types").is_array())
                return fail("missing-types", "Semantic report has no types array");

            const Json* function_type = nullptr;
            for (const auto& type : report.at("types")) {
                if (is_function_type(type)) {
                    function_type = &type;
                    break;
                }
            }
            if (!function_type)
                return fail("no-callable-type", "Semantic report contains no function type with an explicit id");

            request["kind"] = "callableSignature";
            request["typeId"] = function_type->at("id");
        }

        cx::analyzer::Context context(
            cx::analyzer::Snapshot{snapshot, std::filesystem::current_path(), {}});
        context.import_report(report, material);
        const Json result = context.query(request);
        std::cout << result.dump(2) << '\n';
        return std::cout ? 0 : 1;
    } catch (const cx::analyzer::Error& error) {
        return fail(error.code, error.what());
    } catch (const Json::exception& error) {
        return fail("json-error", error.what());
    } catch (const std::exception& error) {
        return fail("runtime-error", error.what());
    }
}
