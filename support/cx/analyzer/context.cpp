// SPDX-License-Identifier: Apache-2.0
#include "context.hpp"
#include "detail.hpp"
#include <algorithm>
#include <limits>
namespace cx::analyzer::detail {
std::string text(const Json& value, const char* field) {
    return value.is_object() && value.contains(field) && value.at(field).is_string() ? value.at(field).get<std::string>() : std::string{};
}
bool natural(const Json& value) { return value.is_number_integer() && (value.is_number_unsigned() || value.get<std::int64_t>() >= 0); }
std::string utf8(const Path& file) { const auto value = file.generic_u8string(); return {reinterpret_cast<const char*>(value.data()), value.size()}; }
std::string source(const std::string& input, const Path& directory) {
    if (input.empty() || input.find('\0') != std::string::npos) return {};
    auto value = input;
    if (value.starts_with("file://")) {
        value.erase(0, 7);
        if (!value.starts_with('/')) return {}; // No remote authority or UNC access.
        std::string decoded;
        const auto hex = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
        for (std::size_t i = 0; i < value.size(); ++i) {
            if (value[i] != '%') { decoded.push_back(value[i]); continue; }
            if (i + 2 >= value.size() || hex(value[i + 1]) < 0 || hex(value[i + 2]) < 0) return {};
            const char byte = static_cast<char>(hex(value[i + 1]) * 16 + hex(value[i + 2]));
            if (!byte) return {}; decoded.push_back(byte); i += 2;
        }
        value = std::move(decoded);
        if (value.size() > 3 && value[0] == '/' && value[2] == ':') value.erase(0, 1);
    } else if (value.find("://") != std::string::npos) return {};
    std::replace(value.begin(), value.end(), '\\', '/');
    if (value.starts_with("//")) return {};
    auto file = Path(std::u8string(reinterpret_cast<const char8_t*>(value.data()), value.size()));
    if (file.is_relative() && !(value.size() > 2 && value[1] == ':')) file = directory / file;
    return utf8(file.lexically_normal());
}
std::optional<std::size_t> byte_point(std::string_view text, const Json& point) {
    if (!point.is_object() || !point.contains("line") || !natural(point.at("line")) || !point.contains("column") || !natural(point.at("column"))) return {};
    const auto line = point.at("line").get<std::uint64_t>(), column = point.at("column").get<std::uint64_t>();
    if (!line || !column) return {};
    std::size_t begin = line == 1 && text.starts_with("\xef\xbb\xbf") ? 3 : 0;
    for (std::uint64_t current = 1; current < line; ++current) { const auto next = text.find('\n', begin); if (next == text.npos) return {}; begin = next + 1; }
    auto end = text.find('\n', begin); if (end == text.npos) end = text.size();
    if (end > begin && text[end - 1] == '\r') --end;
    if (column - 1 > end - begin) return {};
    const auto offset = begin + static_cast<std::size_t>(column - 1);
    if (offset < text.size() && (static_cast<unsigned char>(text[offset]) & 0xc0) == 0x80) return {};
    return offset;
}
std::optional<std::size_t> utf16_point(std::string_view text, const Json& point) {
    if (!point.is_object() || !point.contains("line") || !natural(point.at("line")) || !point.contains("character") || !natural(point.at("character"))) return {};
    const auto line = point.at("line").get<std::uint64_t>(), character = point.at("character").get<std::uint64_t>();
    std::size_t begin = 0;
    for (std::uint64_t current = 0; current < line; ++current) { const auto next = text.find('\n', begin); if (next == text.npos) return {}; begin = next + 1; }
    auto end = text.find('\n', begin); if (end == text.npos) end = text.size();
    if (end > begin && text[end - 1] == '\r') --end;
    std::uint64_t units = 0;
    for (std::size_t at = begin; at <= end;) {
        if (units == character) return at;
        if (at == end) return {};
        const auto lead = static_cast<unsigned char>(text[at]);
        const std::size_t width = lead < 0x80 ? 1 : (lead & 0xe0) == 0xc0 ? 2 : (lead & 0xf0) == 0xe0 ? 3 : (lead & 0xf8) == 0xf0 ? 4 : 0;
        if (!width || width > end - at) return {};
        std::uint32_t scalar = lead & (width == 1 ? 0x7f : width == 2 ? 0x1f : width == 3 ? 0x0f : 0x07);
        for (std::size_t i = 1; i < width; ++i) { const auto next = static_cast<unsigned char>(text[at + i]); if ((next & 0xc0) != 0x80) return {}; scalar = scalar * 64 + (next & 63); }
        if ((width == 2 && scalar < 0x80) || (width == 3 && scalar < 0x800) || (width == 4 && scalar < 0x10000) || scalar > 0x10ffff || (scalar >= 0xd800 && scalar <= 0xdfff)) return {};
        units += scalar > 0xffff ? 2 : 1; if (units > character) return {}; at += width;
    }
    return {};
}
Json location(std::string_view text, std::size_t offset, const std::string& source) {
    std::size_t line = 1, begin = 0;
    for (std::size_t i = 0; i < offset; ++i) if (text[i] == '\n') { ++line; begin = i + 1; }
    return {{"source", source}, {"line", line}, {"column", offset - begin + 1}, {"columnUnit", "byte"}, {"base", 1}};
}
bool native_type(const Json& type) { return type.is_object() && text(type, "kind") == "cx.native-type/1"; }
}
namespace cx::analyzer {
Context::Context(Snapshot snapshot, Limits limits) : snapshot_(snapshot.id), directory_(std::move(snapshot.directory)), limits_(limits) {
    if (directory_.empty()) directory_ = std::filesystem::current_path();
    directory_ = std::filesystem::absolute(directory_).lexically_normal();
    if (detail::source(detail::utf8(directory_), {}).empty()) throw Error("invalid_directory", "Analyzer context directory must be local");
    if (!limits_.reports || !limits_.records || !limits_.path_nodes) throw Error("invalid_limits", "Analyzer limits must be positive");
    std::size_t bytes = 0;
    for (auto& document : snapshot.documents) {
        document.source = detail::source(document.source, directory_);
        if (document.source.empty()) throw Error("invalid_source", "Analyzer documents require explicit local source identities");
        if (document.text.size() > limits_.document_bytes - bytes) throw Error("document_limit", "Analyzer document budget exceeded");
        bytes += document.text.size();
        if (!documents_.emplace(document.source, std::move(document)).second) throw Error("duplicate_source", "Analyzer snapshot contains duplicate source identities");
    }
}
std::optional<Context::Point> Context::point(const Json& raw, const Path& directory) const {
    if (raw.is_object() && raw.contains("columnUnit") && detail::text(raw, "columnUnit") != "byte") return {};
    auto source = detail::source(detail::text(raw, "file"), directory);
    if (source.empty()) source = detail::source(detail::text(raw, "source"), directory);
    const auto found = documents_.find(source); if (found == documents_.end()) return {};
    const auto offset = detail::byte_point(found->second.text, raw); if (!offset) return {};
    return Point{source, *offset, found->second.version, detail::location(found->second.text, *offset, source)};
}
Json Context::provenance(const Material& material, const Json& unit) const {
    return {{"materialId", material.id}, {"material", material.label}, {"format", material.format}, {"unit", unit}, {"snapshot", snapshot_}, {"identityScope", "single-report"}};
}
void Context::limitation(const std::string& code, const std::string& message, const Material& material) {
    if (limitations_.size() < limits_.records) limitations_.push_back({{"code", code}, {"message", message}, {"materialId", material.id}});
}
std::string Context::reason(Json value) {
    if (reasons_.size() >= limits_.records) return {};
    const auto id = "reason-" + std::to_string(reasons_.size() + 1); value["id"] = id; reasons_.push_back(std::move(value)); return id;
}
void Context::diagnostic(const Point& point, const Material& material, const std::string& rule, const std::string& severity,
                         const std::string& message, Json basis, bool advisory) {
    if (diagnostics_.size() >= limits_.records) { limitation("record_limit", "Analyzer diagnostics are bounded", material); return; }
    const auto id = reason({{"kind", rule}, {"source", point.source}, {"offset", point.offset}, {"basis", std::move(basis)},
        {"feasibility", "unknown-unless-explicitly-linked"}, {"provenance", provenance(material)}});
    diagnostics_.push_back({{"source", point.source}, {"offset", point.offset}, {"length", 0}, {"location", point.location},
        {"version", point.version}, {"snapshot", snapshot_}, {"rule", rule}, {"code", rule}, {"severity", severity}, {"message", message},
        {"provider", "CxAanalyzer"}, {"advisory", advisory}, {"reasonId", id}, {"provenance", provenance(material)}});
}
void Context::import_report(const Json& report, std::string label, Path directory) {
    if (materials_.size() >= limits_.reports) throw Error("material_limit", "Analyzer material budget exceeded");
    if (directory.empty()) directory = directory_; else if (directory.is_relative()) directory = directory_ / directory;
    const auto format = report.is_array() ? std::string("record-stream") : detail::text(report, "format");
    Material material{"material-" + std::to_string(materials_.size() + 1), std::move(label), format, std::move(directory)};
    if (report.is_object() && detail::text(report, "factsSchema") == "cxc.lowir-facts.v1") material.format = "cxc.lowir-facts.v1";
    if (material.format.empty()) material.format = detail::text(report, "schema");
    materials_.push_back({{"id", material.id}, {"label", material.label}, {"format", material.format}, {"directory", detail::utf8(material.directory)}});
    if (format == "cx-compile-facts/1") {
        if (!report.contains("units") || !report.at("units").is_array()) throw Error("invalid_material", "Compile facts require units");
        for (const auto& unit : report.at("units")) {
            if (!unit.is_object() || detail::text(unit, "status") != "collected" || !unit.contains("report")) { limitation("uncollected_unit", "Compile-facts unit has no collected report", material); continue; }
            auto cwd = detail::text(unit, "directory");
            auto working = cwd.empty() ? material.directory : Path(std::u8string(reinterpret_cast<const char8_t*>(cwd.data()), cwd.size()));
            if (working.is_relative()) working = material.directory / working;
            const auto source = detail::source(detail::text(unit, "source"), working);
            if (unit.contains("sourceText")) {
                const auto found = documents_.find(source);
                if (found == documents_.end() || unit.at("sourceText") != found->second.text) { limitation("stale_source", "Compile-facts sourceText differs from the owned snapshot", material); continue; }
            }
            import_report(unit.at("report"), material.label + "#" + source, working);
        }
    } else if (material.format == "cxc.editor-facts.v1") { semantic(report, material); raw_reports_.emplace(material.id, report); }
    else if (material.format == "cx-editor-facts/1") editor_facts(report, material);
    else if (material.format == "cxc.lowir-facts.v1") { lowir(report, material); raw_reports_.emplace(material.id, report); }
    else if (report.is_array()) {
        if (report.size() > limits_.records) throw Error("record_limit", "Compiler record stream exceeds analyzer budget");
        for (const auto& record : report) {
            const auto schema = detail::text(record, "schema");
            if (schema == "cxc.diagnostic-facts.v1") compiler_diagnostics(record, material);
            else if (schema == "cxc.overload.v1") overloads(record, material);
            else limitation("unsupported_record", "No supported compiler schema on this record", material);
        }
    } else if (material.format == "cxc.diagnostic-facts.v1") compiler_diagnostics(report, material);
    else if (material.format == "cxc.overload.v1") overloads(report, material);
    else limitation("unsupported_material", "The material is outside the analyzer's actual facts subset", material);
}
Json Context::capabilities() {
    return {{"engine", "CxAanalyzer"}, {"format", "cx-analyzer-capabilities/1"}, {"languages", Json::array({"cpp", "cpp2"})},
        {"owningContext", true}, {"compilerExecuted", false}, {"fullCppChecker", false},
        {"inputs", Json::array({"cxc.editor-facts.v1", "cx-compile-facts/1", "cxc.lowir-facts.v1", "cxc.diagnostic-facts.v1", "cxc.overload.v1", "cx-editor-facts/1"})},
        {"queries", Json::array({"type", "call", "constraint", "path", "effects", "typeGraph", "callableSignature", "typeDecomposition", "typeShapes", "callGraph", "callPath", "ctuEffects", "coffCtuLinks", "atomics", "ownership", "explain", "ranges", "memoryRegions", "typeContext", "lifetimeTimeline", "exceptionFlow", "entities", "dependencyInvalidation", "diagnosticPaths", "constraintContext", "returnOrigins", "atomicCandidates", "lockOrder", "cleanupExits", "directCallConstants", "phiEdgeRanges", "directReturnAliases", "unwindCalls", "callEffectCoverage", "phiIncomingConstants"})}, {"effectSemantics", "program-local-direct-definition-closure"}, {"pathSemantics", "reported-cfg-overapproximation-no-concrete-execution-proof"},
        {"diagnostics", Json::array({"compiler-type-mismatch", "compiler-overload-failure", "uninitialized-local", "null-dereference", "index-range", "integer-divide-by-zero", "signed-divide-overflow", "shift-count-range"})}};
}
Json Context::analyze() const {
    bool errors = false; for (const auto& diagnostic : diagnostics_) errors = errors || diagnostic.at("severity") == "error" || diagnostic.at("severity") == "fatal";
    const bool evidence = !observations_.empty() || !diagnostics_.empty() || !functions_.empty() || !reasons_.empty();
    return {{"format", "cx-analyzer-report/1"}, {"engine", "CxAanalyzer"}, {"snapshot", snapshot_}, {"status", errors ? "reported-errors" : evidence ? "observed-subset" : "unknown"},
        {"fullCppChecker", false}, {"compilerExecuted", false}, {"materials", materials_}, {"observations", observations_},
        {"diagnostics", diagnostics_}, {"pathReasons", reasons_}, {"limitations", limitations_}, {"interproceduralEffects", effect_materials_},
        {"coverage", {{"typeObservations", observations_.size()}, {"reportedFunctions", functions_.size()}, {"pathReasons", reasons_.size()}}}};
}
}
