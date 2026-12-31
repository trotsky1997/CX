// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/json_profile.hpp>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
namespace cx::analyzer {
using Json = nlohmann::json;
using Path = std::filesystem::path;
struct Error : std::runtime_error {
    std::string code;
    Error(std::string code, const std::string& message) : std::runtime_error(message), code(std::move(code)) {}
};
struct Document {
    std::string source, text;
    std::int64_t version = 0;
    std::string language = "cpp";
};
struct Snapshot {
    std::uint64_t id = 0;
    Path directory;
    std::vector<Document> documents;
};
struct Limits {
    std::size_t reports = 128, records = 16384, document_bytes = 16u * 1024u * 1024u, path_nodes = 4096;
};
// An owning, read-only-after-import context. It consumes explicit compiler
// material and never invokes a compiler, reads embedded paths, or executes code.
class Context {
public:
    explicit Context(Snapshot snapshot, Limits limits = {});
    void import_report(const Json& report, std::string material = {}, Path directory = {});
    Json query(const Json& request) const;
    Json analyze() const;
    static Json capabilities();
    std::uint64_t snapshot() const noexcept { return snapshot_; }
private:
    struct Material { std::string id, label, format; Path directory; };
    struct Point { std::string source; std::size_t offset; std::int64_t version; Json location; };
    std::uint64_t snapshot_;
    Path directory_;
    Limits limits_;
    std::map<std::string, Document> documents_;
    std::map<std::string, Json> raw_reports_;
    Json materials_ = Json::array(), observations_ = Json::array(), diagnostics_ = Json::array(), reasons_ = Json::array(), limitations_ = Json::array(), functions_ = Json::array(), effect_materials_ = Json::array();
    std::optional<Point> point(const Json&, const Path&) const;
    void limitation(const std::string&, const std::string&, const Material&);
    Json provenance(const Material&, const Json& unit = nullptr) const;
    std::string reason(Json);
    void diagnostic(const Point&, const Material&, const std::string& rule, const std::string& severity,
                    const std::string& message, Json basis, bool advisory = false);
    void semantic(const Json&, const Material&);
    void editor_facts(const Json&, const Material&);
    void lowir(const Json&, const Material&);
    void compiler_diagnostics(const Json&, const Material&);
    void overloads(const Json&, const Material&);
    Json path_query(const Json&) const;
    Json effects_query(const Json&) const;
    Json compiler_material_query(const Json&, const std::string& kind) const;
};
}
