// SPDX-License-Identifier: Apache-2.0
#include "catalog_conda_removed_versions.hpp"

#include "catalog_conda_repodata_incremental.hpp"

#include <stdexcept>

namespace cx::upstream_native {
namespace {

bool has_suffix(const string& value, const string& suffix) {
    return value.size() >= suffix.size() &&
           value.compare(value.size() - suffix.size(), suffix.size(), suffix) == 0;
}

void validate_filename(const string& filename) {
    if (filename.empty() || filename.find_first_of("/\\") != string::npos ||
        filename.find('\0') != string::npos ||
        !(has_suffix(filename, ".conda") || has_suffix(filename, ".tar.bz2"))) {
        throw std::invalid_argument("invalid conda package filename: " + filename);
    }
}

string required_string(const Json& record, const char* key) {
    const auto it = record.find(key);
    if (it == record.end() || !it->is_string() || it->get<string>().empty()) {
        throw std::invalid_argument(string("package record requires nonempty ") + key);
    }
    return it->get<string>();
}

Json source_row(const string& filename, const string& source_subdir, const Json& record,
                const char* format) {
    if (!record.is_object()) throw std::invalid_argument("package record must be an object");
    Json row = record;
    row["filename"] = filename;
    row["subdir"] = source_subdir;
    row["package_format"] = format;
    row["name"] = required_string(record, "name");
    row["version"] = required_string(record, "version");
    row["build"] = required_string(record, "build");
    const auto build_number = record.find("build_number");
    if (build_number != record.end() && !build_number->is_number_integer())
        throw std::invalid_argument("build_number must be an integer");
    return row;
}

void append_section(const Json& repodata, const char* key, const char* format,
                    const string& subdir, Json& rows) {
    const auto section = repodata.find(key);
    if (section == repodata.end() || !section->is_object())
        throw std::invalid_argument(string("repodata requires object section: ") + key);
    for (auto it = section->begin(); it != section->end(); ++it) {
        validate_filename(it.key());
        const bool conda_format = string(format) == "conda";
        if (conda_format != has_suffix(it.key(), ".conda"))
            throw std::invalid_argument("package filename is in the wrong section: " + it.key());
        rows.push_back(source_row(it.key(), subdir, it.value(), format));
    }
}

} // namespace

Json catalog_conda_removed_versions(const Json& repodata, const string& subdir) {
    if (!repodata.is_object()) throw std::invalid_argument("repodata must be an object");
    if (subdir.empty() || subdir.find_first_of("/\\") != string::npos ||
        subdir.find('\0') != string::npos)
        throw std::invalid_argument("subdir must be a nonempty native name");

    Json records = Json::array();
    append_section(repodata, "packages", "tar.bz2", subdir, records);
    append_section(repodata, "packages.conda", "conda", subdir, records);

    Json removed = Json::array();
    const auto removed_it = repodata.find("removed");
    if (removed_it != repodata.end()) {
        if (!removed_it->is_array()) throw std::invalid_argument("removed must be an array");
        for (const auto& item : *removed_it) {
            if (!item.is_string()) throw std::invalid_argument("removed entries must be strings");
            const string filename = item.get<string>();
            validate_filename(filename);
            removed.push_back(Json{{"filename", filename}, {"subdir", subdir}});
        }
    }

    // Current rows are the explicit package sections. The removed list is
    // preserved as independent evidence and is never expanded into guessed
    // name/version/build records.
    return Json{{"records", std::move(records)},
                {"removed", std::move(removed)},
                {"coverage", Json{{"subdir", subdir}, {"complete", true},
                                  {"source", "explicit-repodata"}}}};
}

} // namespace cx::upstream_native
