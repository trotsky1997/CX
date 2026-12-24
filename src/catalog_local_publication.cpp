// SPDX-License-Identifier: Apache-2.0
#include "catalog_local_publication.hpp"
#include "catalog_flow_dispatch.hpp"
#include "catalog_read_detail.hpp"
#include "catalog_aliases.hpp"
#include "catalog_compressed_plan.hpp"
#include "catalog_gzip_writer.hpp"
#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#ifdef _WIN32
#include <windows.h>
#endif

namespace cx::upstream_native {
namespace {
using namespace catalog_read_detail;
Path local_path(const Path& input) {
    const auto text = u8(input);
    if (text.empty() || text.find('\0') != string::npos || text.find("://") != string::npos || text.starts_with("//") || text.starts_with("\\\\") ||
        (input.has_root_name() && !input.is_absolute())) fail("catalog_publication_path", "an explicit ordinary local path is required");
    return fs::absolute(input).lexically_normal();
}
string key(const Path& file) {
    auto result = u8(file);
#ifdef _WIN32
    std::transform(result.begin(), result.end(), result.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
#endif
    return result;
}
void ordinary_chain(const Path& input) {
    auto current = input.root_path();
    for (const auto& part : input.relative_path()) {
        current /= part;
        std::error_code error;
        const auto status = fs::symlink_status(current, error);
        if (error == std::errc::no_such_file_or_directory || status.type() == fs::file_type::not_found) break;
        if (error || fs::is_symlink(status)) fail("catalog_publication_path", "publication paths cannot contain linked or unreadable components");
    }
}
string snapshot_path(const string& snapshot) {
    if (snapshot.empty() || snapshot.size() > 64 || std::any_of(snapshot.begin(), snapshot.end(), [](unsigned char c) { return c < 32 || c == 127; }))
        fail("catalog_publication_snapshot", "snapshot must contain 1 to 64 bytes of explicit non-control text");
    // Reversible filename encoding, not a digest or a derived content identity.
    static constexpr char digits[] = "0123456789abcdef";
    string result = "snapshots/snapshot-";
    for (const unsigned char c : snapshot) { result += digits[c >> 4]; result += digits[c & 15]; }
    return result;
}
Json manifest(const Path& root, const Bounds& bounds) {
    ordinary_chain(root);
    const auto file = checked_file(root, Json("publication.json"), "catalog publication");
    auto value = parse_json(read_bounded(file, bounds.max_manifest_bytes, "catalog publication"), "catalog publication", bounds.max_depth);
    if (!value.is_object() || value.value("format", string{}) != "cx-catalog-publication/1" || !value.contains("snapshots") ||
        !value.at("snapshots").is_array() || value.at("snapshots").size() > 4096)
        fail("catalog_publication_schema", "expected a bounded cx-catalog-publication/1 manifest");
    require_string(value, "activeSnapshot");
    std::set<string> ids, paths;
    for (const auto& entry : value.at("snapshots")) {
        require_string(entry, "id"); require_string(entry, "path");
        const auto id = entry.at("id").get<string>(), name = entry.at("path").get<string>();
        if (snapshot_path(id) != name || !ids.insert(id).second || !paths.insert(name).second)
            fail("catalog_publication_schema", "snapshot IDs and contained paths must be unique and use their declared reversible filename");
        static_cast<void>(relative_path(entry.at("path"), "publication snapshot"));
    }
    if (!ids.contains(value.at("activeSnapshot").get<string>())) fail("catalog_publication_schema", "activeSnapshot has no published entry");
    return value;
}
void commit_manifest(const Path& root, const Json& value) {
    const auto next = root / "publication.pending.json", target = root / "publication.json";
    for (const auto& file : {next, target}) if (fs::is_symlink(file) || (fs::exists(file) && !fs::is_regular_file(file)))
        fail("catalog_publication_destination", "publication manifest destinations must be ordinary files");
    write(next, value.dump(2) + "\n");
#ifdef _WIN32
    if (!MoveFileExW(next.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        fail("catalog_publication_commit", "cannot replace the publication manifest; existing active snapshot remains selected");
#else
    std::error_code error;
    fs::rename(next, target, error);
    if (error) fail("catalog_publication_commit", "cannot replace the publication manifest; existing active snapshot remains selected");
#endif
}
}
CatalogPublicationInput select_catalog_publication(const Path& input, const string& snapshot, const Bounds& bounds) {
    const auto original = local_path(input);
    Path root;
    if (fs::is_directory(original) && fs::exists(original / "publication.json")) root = original;
    else if (original.filename() == "publication.json" && fs::is_regular_file(original)) root = original.parent_path();
    else return {original, nullptr};
    if (fs::exists(root / "catalog.json") || fs::exists(root / "manifest.json") || fs::exists(root / "index.json"))
        fail("catalog_publication_ambiguous", "publication root also declares another catalog format; select an explicit snapshot directory");
    const auto index = manifest(root, bounds);
    const auto selected = snapshot.empty() ? index.at("activeSnapshot").get<string>() : snapshot;
    for (const auto& entry : index.at("snapshots")) if (entry.at("id") == selected) {
        const auto name = entry.at("path").get<string>();
        // Inspect only the selected manifest path. Missing unrelated snapshots
        // remain an inventory matter, not an eager full-publication failure.
        const auto file = checked_file(root, Json(name + "/catalog.json"), "publication snapshot manifest");
        const auto declared = parse_json(read_bounded(file, bounds.max_manifest_bytes, "publication snapshot manifest"), "publication snapshot manifest", bounds.max_depth);
        if (!observation_catalog(declared) || declared.value("snapshotId", string{}) != selected)
            fail("catalog_publication_snapshot", "selected snapshot manifest does not declare the publication entry's snapshot ID");
        return {file.parent_path(), {{"root", u8(root)}, {"snapshotId", selected}, {"path", name},
            {"activeSnapshot", index.at("activeSnapshot")}, {"relocatable", true}}};
    }
    fail("catalog_publication_snapshot_missing", "requested snapshot is absent from this local publication: " + selected);
}
Json catalog_publication_info(const Path& input, const string& snapshot, const Bounds& bounds) {
    const auto selected = select_catalog_publication(input, snapshot, bounds);
    if (selected.publication.is_null()) fail("catalog_publication_required", "publication-info requires a local publication root");
    const auto root = path(selected.publication.at("root").get<string>());
    return {{"format", "cx-catalog-publication-info/1"}, {"publication", manifest(root, bounds)}, {"selected", selected.publication},
        {"recordsRead", false}, {"consumptionAllowed", false}};
}
Json publish_catalog_local(const std::vector<Path>& inputs, const Path& destination, const string& snapshot,
                           const ShardPlanOptions& options, const Bounds& bounds, const string& compression) {
    if (compression != "none" && compression != "gzip") fail("catalog_publication_compression", "use explicit none or gzip observation compression");
    if (inputs.empty() || inputs.size() > 256) fail("catalog_publication_inputs", "provide 1 to 256 explicit local catalog inputs");
    if (!options.max_records_per_shard || options.max_records_per_shard > bounds.max_records || !options.max_uncompressed_shard_bytes ||
        options.max_uncompressed_shard_bytes > bounds.max_shard_bytes) fail("catalog_publication_bounds", "shard limits must fit the configured reader bounds");
    const auto relative = snapshot_path(snapshot);
    const auto root = local_path(destination);
    ordinary_chain(root);
    if (fs::exists(root) && !fs::is_directory(root)) fail("catalog_publication_destination", "destination must be an ordinary directory");
    const auto destination_key = key(fs::weakly_canonical(root));
    Catalog combined; combined.manifest = {{"snapshotId", snapshot}, {"sources", Json::array()}};
    Json input_coverage = Json::array(), input_snapshots = Json::array();
    std::map<string, Json> sources;
    AliasDocument aliases;
    std::size_t total_bytes = 0;
    for (const auto& raw : inputs) {
        const auto input = local_path(raw);
        const auto source_key = key(fs::weakly_canonical(input));
        if (source_key == destination_key || source_key.starts_with(destination_key + "/") ||
            (fs::is_directory(input) && destination_key.starts_with(source_key + "/")))
            fail("catalog_publication_overlap", "publication destination and its inputs must be separate local paths");
        const auto catalog = load_catalog_input(input, bounds);
        if (catalog.manifest.contains("aliases")) {
            const auto declared = parse_catalog_aliases(catalog.manifest.at("aliases").dump(), bounds);
            aliases.aliases.insert(aliases.aliases.end(), declared.aliases.begin(), declared.aliases.end());
        }
        const auto metadata_bytes = catalog.manifest.dump().size() + catalog.coverage.dump().size() + catalog.issues.dump().size();
        if (metadata_bytes > bounds.max_total_bytes - total_bytes) fail("catalog_publication_bounds", "combined source metadata exceeds its byte budget");
        total_bytes += metadata_bytes;
        input_coverage.push_back(catalog.coverage);
        for (const auto& issue : catalog.issues) combined.issues.push_back(issue);
        input_snapshots.push_back({{"snapshotId", catalog.manifest.value("snapshotId", Json{})}, {"id", catalog.manifest.value("id", Json{})}});
        if (catalog.manifest.contains("sources")) {
            if (!catalog.manifest.at("sources").is_array()) fail("catalog_publication_sources", "input manifest sources must be an array");
            for (const auto& source : catalog.manifest.at("sources")) {
                require_string(source, "id");
                const auto id = source.at("id").get<string>();
                if (const auto previous = sources.find(id); previous != sources.end() && previous->second != source)
                    fail("catalog_publication_sources", "input source ID refers to different provenance; publish separate snapshots instead");
                sources[id] = source;
            }
        }
        for (const auto& record : catalog.records) {
            json_depth(record, 0, bounds.max_depth); observation_record_shape(record);
            const auto bytes = record.dump().size() + 1;
            if (combined.records.size() >= bounds.max_records || bytes > bounds.max_total_bytes - total_bytes)
                fail("catalog_publication_bounds", "combined local metadata exceeds the configured record/byte budget");
            total_bytes += bytes; combined.records.push_back(record);
        }
    }
    for (const auto& [id, source] : sources) { (void)id; combined.manifest["sources"].push_back(source); }
    combined.manifest["inputSnapshots"] = input_snapshots;
    combined.manifest["collectionIssues"] = combined.issues;
    if (!aliases.aliases.empty()) combined.manifest["aliases"] = describe_catalog_aliases(aliases);
    combined.coverage = {{"status", "combined-local-inputs"}, {"inputs", std::move(input_coverage)}};
    auto shard_options = options; shard_options.observation_records = true;
    auto plan = plan_catalog_shards(combined, shard_options);
    if (compression == "gzip") {
        CompressedShardPlanOptions encoded;
        encoded.include_content_hash = false; encoded.require_smaller_output = false; encoded.fallback_to_uncompressed = false;
        encoded.compressor = [&](std::string_view bytes) { return encode_catalog_gzip(bytes, bounds.max_expanded_bytes, bounds.max_shard_bytes); };
        plan = compress_catalog_shard_plan(plan, encoded);
    }
    auto planned_manifest = Json::parse(plan.files.at("catalog.json"));
    std::size_t read_budget = plan.files.at("catalog.json").size();
    if (read_budget > bounds.max_total_bytes) fail("catalog_publication_bounds", "planned manifest exceeds its total reader budget");
    for (const auto& shard : planned_manifest.at("shards")) {
        const auto stored = plan.files.at(shard.at("path").get<string>()).size();
        if (stored > bounds.max_total_bytes - read_budget) fail("catalog_publication_bounds", "stored shards exceed the configured reader byte budget");
        read_budget += stored;
        if (shard.at("compression") == "gzip") {
            const auto expanded = catalog_read_detail::unsigned_field(shard, "uncompressedBytes");
            if (expanded > bounds.max_total_bytes - read_budget) fail("catalog_publication_bounds", "gzip expansion exceeds the configured reader byte budget");
            read_budget += expanded;
        }
    }
    if (plan.files.at("catalog.json").size() > bounds.max_manifest_bytes)
        fail("catalog_publication_bounds", "publication shard manifest exceeds its configured byte budget");
    if (fs::exists(root) && !fs::is_empty(root) && !fs::is_regular_file(root / "publication.json"))
        fail("catalog_publication_destination", "destination must be empty or an existing local publication");
    fs::create_directories(root);
    if (fs::is_symlink(root / "publication.lock") || (fs::exists(root / "publication.lock") && !fs::is_regular_file(root / "publication.lock")))
        fail("catalog_publication_destination", "publication writer lock must be an ordinary local file");
    Lock writer(root / "publication.lock");
    Json index{{"format", "cx-catalog-publication/1"}, {"activeSnapshot", snapshot}, {"snapshots", Json::array()}};
    if (fs::exists(root / "publication.json")) index = manifest(root, bounds);
    for (const auto& entry : index.at("snapshots")) if (entry.at("id") == snapshot)
        fail("catalog_publication_immutable", "snapshot ID is already published; select a new explicit snapshot ID");
    if (index.at("snapshots").size() >= 4096) fail("catalog_publication_bounds", "publication already contains the maximum snapshot count");
    const auto version_root = local(root, relative, "publication snapshot output");
    if (fs::exists(version_root)) fail("catalog_publication_conflict", "snapshot output already exists, including unfinished previous output");
    fs::create_directories(version_root);
    const auto write_entry = [&](const string& name, const string& bytes) {
        const auto file = local(version_root, name, "publication shard output");
        fs::create_directories(file.parent_path()); write(file, bytes);
    };
    for (const auto& [name, bytes] : plan.files) if (name != "catalog.json") write_entry(name, bytes);
    write_entry("catalog.json", plan.files.at("catalog.json"));
    index["snapshots"].push_back({{"id", snapshot}, {"path", relative}, {"recordCount", combined.records.size()},
        {"shardCount", planned_manifest.at("shards").size()}});
    index["activeSnapshot"] = snapshot;
    if (index.dump().size() > bounds.max_manifest_bytes) fail("catalog_publication_bounds", "publication index exceeds its configured byte budget");
    commit_manifest(root, index);
    return {{"format", "cx-catalog-local-publication/1"}, {"ok", true}, {"written", true}, {"destination", u8(root)},
        {"snapshotId", snapshot}, {"snapshotPath", relative}, {"records", combined.records.size()},
        {"shards", planned_manifest.at("shards").size()}, {"publication", index},
        {"compression", planned_manifest.at("compression")}, {"coverage", combined.coverage}, {"issues", combined.issues},
        {"relocatable", true}, {"materialized", false}, {"consumptionAllowed", false}};
}
}
