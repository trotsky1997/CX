// SPDX-License-Identifier: Apache-2.0
#include "catalog_conda_repodata_incremental.hpp"

#include <stdexcept>

namespace cx::upstream_native {
namespace {

bool has_suffix(const string& value, const string& suffix) {
    return value.size() >= suffix.size() &&
           value.compare(value.size() - suffix.size(), suffix.size(), suffix) == 0;
}

string required_string(const Json& object, const char* key) {
    const auto it = object.find(key);
    if (it == object.end() || !it->is_string() || it->get<string>().empty())
        throw std::invalid_argument(string("expected nonempty string: ") + key);
    return it->get<string>();
}

const char* package_section(const string& filename) {
    if (filename.find_first_of("/\\") != string::npos ||
        filename.find('\0') != string::npos)
        throw std::invalid_argument("filename must be a native basename");
    if (filename.size() > 6 && has_suffix(filename, ".conda"))
        return "packages.conda";
    if (filename.size() > 8 && has_suffix(filename, ".tar.bz2"))
        return "packages";
    throw std::invalid_argument("unsupported package filename: " + filename);
}

void validate_record(const Json& record) {
    if (!record.is_object())
        throw std::invalid_argument("package record must be an object");
    required_string(record, "name");
    required_string(record, "version");
    required_string(record, "build");
    const auto subdir = record.find("subdir");
    if (subdir != record.end() && (!subdir->is_string() || subdir->get<string>().empty()))
        throw std::invalid_argument("subdir must be a nonempty string");
    for (const char* key : {"depends", "constrains"}) {
        const auto it = record.find(key);
        if (it == record.end()) continue;
        if (!it->is_array())
            throw std::invalid_argument(string(key) + " must be an array");
        for (const auto& item : *it)
            if (!item.is_string())
                throw std::invalid_argument(string(key) + " entries must be strings");
    }
}

void validate_keys(const Json& object, bool with_record) {
    for (auto it = object.begin(); it != object.end(); ++it) {
        const string key = it.key();
        if (key != "op" && key != "filename" && !(with_record && key == "record"))
            throw std::invalid_argument("unsupported operation field: " + key);
    }
}

} // namespace

Json apply_conda_repodata_incremental(const Json& repodata, const Json& patch) {
    if (!repodata.is_object())
        throw std::invalid_argument("repodata must be an object");
    for (const char* section : {"packages", "packages.conda"}) {
        const auto it = repodata.find(section);
        if (it == repodata.end() || !it->is_object())
            throw std::invalid_argument(string("repodata requires object section: ") + section);
    }
    if (!patch.is_object() || patch.size() != 1 ||
        patch.find("operations") == patch.end() || !patch.at("operations").is_array())
        throw std::invalid_argument("unsupported patch: expected an operations array");

    Json result = repodata;
    for (const auto& operation : patch.at("operations")) {
        if (!operation.is_object())
            throw std::invalid_argument("operation must be an object");
        const string op = required_string(operation, "op");
        if (op != "add" && op != "update" && op != "remove" && op != "revoke")
            throw std::invalid_argument("unsupported operation: " + op);
        const bool needs_record = op == "add" || op == "update";
        validate_keys(operation, needs_record);
        const string filename = required_string(operation, "filename");
        Json& section = result[package_section(filename)];
        const bool exists = section.find(filename) != section.end();
        if (op == "add" && exists)
            throw std::invalid_argument("package already exists: " + filename);
        if (op != "add" && !exists)
            throw std::invalid_argument("package not found: " + filename);

        if (needs_record) {
            const auto record = operation.find("record");
            if (record == operation.end() || !record->is_object())
                throw std::invalid_argument("operation requires an object record");
            Json updated = op == "add" ? Json::object() : section.at(filename);
            if (!updated.is_object())
                throw std::invalid_argument("existing package record must be an object");
            if (op == "update") {
                // Preserve explicit native identity of an existing filename.
                // A metadata update may amend dependency/other observations,
                // but re-identification needs an explicit remove/add.
                for (const char* field : {"name", "version", "build", "subdir"})
                    if (updated.contains(field) && record->contains(field) &&
                        updated.at(field) != record->at(field))
                        throw std::invalid_argument(string("update changes declared package identity: ") + field);
            }
            for (auto it = record->begin(); it != record->end(); ++it)
                updated[it.key()] = it.value();
            validate_record(updated);
            section[filename] = updated;
        } else if (op == "remove") {
            section.erase(filename);
        } else {
            Json& record = section[filename];
            validate_record(record);
            record["revoked"] = true;
        }
    }
    return result;
}

} // namespace cx::upstream_native
