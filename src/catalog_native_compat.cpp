// SPDX-License-Identifier: Apache-2.0
#include "catalog_flow.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <system_error>
#include <utility>

namespace cx::upstream_native {
namespace {

struct IndexTarget {
    Path root;
    Path index_file;
};

void check_ordinary_non_symlink(const fs::file_status& st, const Path& target, bool allow_directory) {
    const fs::file_type type = st.type();
    if (type == fs::file_type::not_found || type == fs::file_type::none) {
        cx::fail("not_found", "native index path does not exist: " + cx::u8(target));
    }
    if (type == fs::file_type::symlink) {
        cx::fail("invalid_path", "symlinks are not permitted for native index input: " + cx::u8(target));
    }
    if (type == fs::file_type::regular) {
        return;
    }
    if (allow_directory && type == fs::file_type::directory) {
        return;
    }
    cx::fail("invalid_path", "native index path must be an ordinary file" +
                                   string(allow_directory ? " or directory: " : ": ") + cx::u8(target));
}

IndexTarget resolve_index_target(const Path& index) {
    if (index.empty()) {
        cx::fail("invalid_argument", "native index path must not be empty");
    }

    std::error_code ec;
    const fs::file_status root_status = fs::symlink_status(index, ec);
    if (ec) {
        cx::fail("io_error", "failed to inspect native index path " + cx::u8(index) + ": " + ec.message());
    }
    check_ordinary_non_symlink(root_status, index, true);

    if (root_status.type() == fs::file_type::directory) {
        const Path index_file = index / "index.json";
        const fs::file_status file_status = fs::symlink_status(index_file, ec);
        if (ec) {
            cx::fail("io_error",
                     "failed to inspect native index file " + cx::u8(index_file) + ": " + ec.message());
        }
        check_ordinary_non_symlink(file_status, index_file, false);
        return IndexTarget{index, index_file};
    }

    const Path parent = index.parent_path();
    return IndexTarget{parent.empty() ? Path(".") : parent, index};
}

string read_bounded_file(const Path& file, std::size_t max_bytes) {
    std::error_code ec;
    const std::uintmax_t reported_size = fs::file_size(file, ec);
    if (ec) {
        cx::fail("io_error", "failed to stat native index file " + cx::u8(file) + ": " + ec.message());
    }
    if (reported_size > static_cast<std::uintmax_t>(max_bytes)) {
        cx::fail("limit_exceeded", "native index file exceeds manifest byte bound: " + cx::u8(file));
    }

    std::ifstream input(file, std::ios::binary);
    if (!input.is_open()) {
        cx::fail("io_error", "failed to open native index file: " + cx::u8(file));
    }

    string content;
    content.reserve(static_cast<std::size_t>(reported_size));

    char buffer[65536];
    while (input) {
        input.read(buffer, sizeof(buffer));
        const std::streamsize got = input.gcount();
        if (got > 0) {
            const std::size_t chunk = static_cast<std::size_t>(got);
            if (chunk > max_bytes || content.size() > max_bytes - chunk) {
                cx::fail("limit_exceeded", "native index file exceeded manifest byte bound while reading: " + cx::u8(file));
            }
            content.append(buffer, chunk);
        }
    }

    if (input.bad()) {
        cx::fail("io_error", "failed while reading native index file: " + cx::u8(file));
    }
    if (content.empty()) {
        cx::fail("invalid_format", "native index file is empty: " + cx::u8(file));
    }
    return content;
}

void validate_json_depth(const string& raw, std::size_t max_depth, const Path& file) {
    bool in_string = false;
    bool escaped = false;
    std::size_t depth = 0;

    for (char ch : raw) {
        if (in_string) {
            if (escaped) {
                escaped = false;
            } else if (ch == '\\') {
                escaped = true;
            } else if (ch == '"') {
                in_string = false;
            }
            continue;
        }

        if (ch == '"') {
            in_string = true;
        } else if (ch == '{' || ch == '[') {
            ++depth;
            if (depth > max_depth) {
                cx::fail("limit_exceeded", "native index JSON exceeds max_depth bound: " + cx::u8(file));
            }
        } else if (ch == '}' || ch == ']') {
            if (depth > 0) {
                --depth;
            }
        }
    }
}

string resolve_registry_label(const Json& doc, const Path& supplied_index) {
    if (doc.contains("registry")) {
        const Json& reg = doc["registry"];
        if (reg.is_string() && !reg.get_ref<const string&>().empty()) {
            return reg.get_ref<const string&>();
        }
        if (reg.is_object()) {
            for (const char* key : {"label", "name", "id", "root"}) {
                if (reg.contains(key) && reg[key].is_string() && !reg[key].get_ref<const string&>().empty()) {
                    return reg[key].get_ref<const string&>();
                }
            }
        }
    }
    if (doc.contains("label") && doc["label"].is_string() && !doc["label"].get_ref<const string&>().empty()) {
        return doc["label"].get_ref<const string&>();
    }
    return cx::u8(supplied_index);
}

Json build_package_payload(const string& pkg_name,
                           const string& version,
                           const Json& pkg_obj,
                           const Json& release,
                           bool yanked) {
    Json pkg = Json::object();
    pkg["format"] = "cx-package/1";
    pkg["name"] = pkg_name;
    pkg["version"] = version;
    if (pkg_obj.contains("owner") && pkg_obj["owner"].is_string()) {
        pkg["owner"] = pkg_obj["owner"];
    }
    if (release.contains("cpp")) {
        pkg["cpp"] = release["cpp"];
    }
    if (release.contains("metadataTarget")) {
        pkg["metadataTarget"] = release["metadataTarget"];
    }
    pkg["yanked"] = yanked;
    pkg["release"] = release;
    pkg["source"] = release.contains("source") ? release["source"] : Json::object();
    pkg["exports"] = release.contains("exports") ? release["exports"] : Json::array();
    if (release.contains("dependencies")) {
        pkg["dependencies"] = release["dependencies"];
    } else if (release.contains("deps")) {
        pkg["dependencies"] = release["deps"];
    } else {
        pkg["dependencies"] = Json::array();
    }
    return pkg;
}

Json build_upstream_record(const string& registry_label,
                           const Path& index_file,
                           const string& pkg_name,
                           const string& version,
                           const Json& pkg_obj,
                           const Json& release,
                           bool yanked) {
    const string native_id = pkg_name + "@" + version;

    Json identity = Json::object();
    identity["provider"] = "cx";
    identity["registry"] = registry_label;
    identity["name"] = pkg_name;
    identity["version"] = version;
    identity["nativeId"] = native_id;

    Json observed = Json::object();
    observed["nativeId"] = native_id;
    observed["sourceFormat"] = "cx-index/1";
    observed["indexPath"] = cx::u8(index_file);
    observed["yanked"] = yanked;
    observed["metadataOnly"] = true;
    observed["verified"] = false;
    observed["resolverAuthorized"] = false;

    Json record = Json::object();
    record["format"] = "cx-upstream-record/1";
    record["id"] = native_id;
    record["identity"] = std::move(identity);
    record["observed"] = std::move(observed);
    record["package"] = build_package_payload(pkg_name, version, pkg_obj, release, yanked);
    return record;
}

} // namespace

Catalog native_index_catalog(const Path& index, const Bounds& bounds) {
    const IndexTarget target = resolve_index_target(index);
    const std::size_t max_bytes = std::min(bounds.max_manifest_bytes, bounds.max_total_bytes);
    const string raw = read_bounded_file(target.index_file, max_bytes);
    validate_json_depth(raw, bounds.max_depth, target.index_file);

    Json doc;
    try {
        doc = Json::parse(raw);
    } catch (const Json::parse_error& err) {
        cx::fail("invalid_format", "failed to parse native index JSON " + cx::u8(target.index_file) + ": " + err.what());
    }

    if (!doc.is_object()) {
        cx::fail("invalid_format", "native index root must be a JSON object: " + cx::u8(target.index_file));
    }
    if (doc.contains("format")) {
        if (!doc["format"].is_string() || doc["format"].get_ref<const string&>() != "cx-index/1") {
            cx::fail("invalid_format", "unsupported native index format; expected cx-index/1");
        }
    }
    if (!doc.contains("packages") || !doc["packages"].is_object()) {
        cx::fail("invalid_format", "native index must contain a packages object: " + cx::u8(target.index_file));
    }

    const string registry_label = resolve_registry_label(doc, index);
    const Json& packages = doc["packages"];

    Catalog catalog;
    catalog.root = target.root;
    catalog.records = Json::array();

    std::set<string> seen_ids;
    std::size_t package_count = 0;
    std::size_t yanked_count = 0;

    for (const auto& entry : packages.items()) {
        const string& pkg_name = entry.key();
        const Json& pkg_obj = entry.value();
        if (pkg_name.empty()) {
            cx::fail("invalid_format", "native index package name must not be empty");
        }
        if (!pkg_obj.is_object()) {
            cx::fail("invalid_format", "native index package entry must be an object: " + pkg_name);
        }
        if (pkg_obj.contains("owner") && !pkg_obj["owner"].is_null() && !pkg_obj["owner"].is_string()) {
            cx::fail("invalid_format", "native index package owner must be a string: " + pkg_name);
        }
        if (!pkg_obj.contains("versions") || !pkg_obj["versions"].is_array()) {
            cx::fail("invalid_format", "native index package must contain a versions array: " + pkg_name);
        }

        ++package_count;
        for (const Json& release : pkg_obj["versions"]) {
            if (catalog.records.size() >= bounds.max_records) {
                cx::fail("limit_exceeded", "native index exceeds max_records bound");
            }
            if (!release.is_object()) {
                cx::fail("invalid_format", "native index release entry must be an object for package: " + pkg_name);
            }
            if (!release.contains("version") || !release["version"].is_string() ||
                release["version"].get_ref<const string&>().empty()) {
                cx::fail("invalid_format", "native index release must contain a non-empty string version for package: " + pkg_name);
            }
            if (release.contains("yanked") && !release["yanked"].is_boolean()) {
                cx::fail("invalid_format", "native index release yanked field must be a boolean for package: " + pkg_name);
            }

            const string& version = release["version"].get_ref<const string&>();
            const string native_id = pkg_name + "@" + version;
            if (!seen_ids.insert(native_id).second) {
                cx::fail("invalid_format", "duplicate native release id in index: " + native_id);
            }

            const bool yanked = release.contains("yanked") ? release["yanked"].get<bool>() : false;
            if (yanked) {
                ++yanked_count;
            }

            catalog.records.push_back(
                build_upstream_record(registry_label, target.index_file, pkg_name, version, pkg_obj, release, yanked));
        }
    }

    const std::size_t record_count = catalog.records.size();

    Json manifest = Json::object();
    manifest["format"] = "cx-index/1";
    manifest["provider"] = "cx";
    manifest["registry"] = registry_label;
    manifest["indexFile"] = cx::u8(target.index_file);
    manifest["packageCount"] = package_count;
    manifest["recordCount"] = record_count;
    manifest["yankedCount"] = yanked_count;
    manifest["metadataOnly"] = true;
    manifest["resolverAuthorized"] = false;
    catalog.manifest = std::move(manifest);

    Json coverage = Json::object();
    coverage["mode"] = "native-published-metadata-only";
    coverage["metadataOnly"] = true;
    coverage["sourcePayloadsRead"] = false;
    coverage["digestsComputed"] = false;
    coverage["digestsVerified"] = false;
    coverage["versionsNormalized"] = false;
    coverage["resolverAuthorized"] = false;
    coverage["provider"] = "cx";
    coverage["registry"] = registry_label;
    coverage["sourceFormat"] = "cx-index/1";
    coverage["packageCount"] = package_count;
    coverage["recordCount"] = record_count;
    coverage["yankedCount"] = yanked_count;
    coverage["note"] =
        "Native published metadata only; source payloads unread, digests unverified, and native consumption remains handled by the original resolver.";
    catalog.coverage = std::move(coverage);

    return catalog;
}

} // namespace cx::upstream_native
