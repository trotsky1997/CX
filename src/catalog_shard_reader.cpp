// SPDX-License-Identifier: Apache-2.0
#include "catalog_shard_reader.hpp"
#include "catalog_read_detail.hpp"
#include "catalog_flow_dispatch.hpp"
#include "native_catalog_extensions.hpp"
#include "catalog_offline_inputs.hpp"
#include "catalog_local_publication.hpp"
#include <algorithm>
#include <array>
#include <fstream>
#include <functional>
#include <limits>
#include <set>
#include <string_view>

namespace cx::upstream_native {
namespace {
using namespace catalog_read_detail;

// Reuse the ordinary query predicate, ordering and projections. Only a batch
// and the requested best candidates are retained, not the catalog's records.
struct Selection {
    Query keep;
    Catalog batch, best;
    std::size_t total = 0;
    struct Checkpoint { Json records; std::size_t total; };
    explicit Selection(const Query& query) : keep(query) {
        keep.operation = "search";
        keep.include_package = true;
    }
    void flush() {
        if (batch.records.empty()) return;
        auto matches = query_catalog({batch}, keep);
        const auto count = matches.at("total").get<std::size_t>();
        if (count > std::numeric_limits<std::size_t>::max() - total)
            fail("catalog_limit", "query match count exceeds supported range");
        total += count;
        Catalog merged;
        merged.records = std::move(best.records);
        for (auto& record : matches.at("records")) merged.records.push_back(std::move(record));
        auto selected = query_catalog({merged}, keep);
        best.records = std::move(selected.at("records"));
        batch.records = Json::array();
    }
    void add(Json record) {
        batch.records.push_back(std::move(record));
        if (batch.records.size() == 128) flush();
    }
    Checkpoint checkpoint() { flush(); return {best.records, total}; }
    void rollback(Checkpoint saved) {
        best.records = std::move(saved.records);
        batch.records = Json::array();
        total = saved.total;
    }
};

struct Statistics {
    std::size_t declared = 0, selected = 0, read = 0, skipped_provider = 0, skipped_coordinate = 0;
    std::size_t failed = 0, missing = 0, scanned_records = 0, scanned_bytes = 0;
    Json report() const {
        return {{"declared", declared}, {"selected", selected}, {"read", read},
            {"skippedProvider", skipped_provider}, {"failed", failed}, {"missing", missing},
            {"skippedRecordId", skipped_coordinate},
            {"notVisited", declared - std::min(declared, read + skipped_provider + skipped_coordinate + failed)},
            {"scannedRecords", scanned_records}, {"scannedBytes", scanned_bytes}};
    }
};

void add_context(Json& sources, const Catalog& catalog) {
    Query none;
    none.limit = 0;
    auto report = query_catalog({catalog}, none);
    for (auto& source : report.at("sources")) sources.push_back(std::move(source));
}

void for_lines(std::string_view bytes, const std::function<void(std::string_view)>& line) {
    for (std::size_t begin = 0; begin < bytes.size();) {
        const auto newline = bytes.find('\n', begin);
        const auto end = newline == bytes.npos ? bytes.size() : newline;
        line(bytes.substr(begin, end - begin));
        if (newline == bytes.npos) break;
        begin = newline + 1;
    }
}

void read_shard(const Path& root, const Json& spec, const string& provider,
                const Bounds& bounds, std::size_t& source_bytes, std::size_t& source_records,
                Statistics& statistics, Selection& selection, bool observations) {
    const auto relative = relative_path(spec.at("path"), "shard");
    std::error_code ec;
    const auto status = fs::symlink_status(root / relative, ec);
    if ((ec == std::errc::no_such_file_or_directory) || (!ec && !fs::exists(status)))
        fail("catalog_shard_missing", "selected catalog shard is missing: " + u8(relative));
    const auto file = checked_file(root, spec.at("path"), "shard");
    const auto declared_count = unsigned_field(spec, "recordCount");
    const auto declared_size = unsigned_field(spec, "uncompressedBytes");
    const auto remaining = bounds.max_total_bytes >= source_bytes ? bounds.max_total_bytes - source_bytes : 0;
    const auto allowance = std::min(bounds.max_shard_bytes, remaining);
    std::size_t records = 0, raw_size = 0;
    const auto consume = [&](std::string_view line) {
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.empty()) return;
        auto record = parse_json(string(line), "catalog record", bounds.max_depth);
        if (observations) observation_record_shape(record); else record_shape(record);
        if (!provider.empty() && record.at("identity").value("provider", string{}) != provider)
            fail("catalog_shard_provider", "record provider differs from the selected shard declaration");
        if (++source_records > bounds.max_records)
            fail("catalog_limit", "catalog exceeds the configured record limit");
        ++records;
        ++statistics.scanned_records;
        selection.add(std::move(record));
    };
    if (spec.at("compression") == "gzip") {
        auto compressed = read_bounded(file, allowance, "catalog shard");
        source_bytes += compressed.size();
        statistics.scanned_bytes += compressed.size();
        const auto expanded_allowance = bounds.max_total_bytes >= source_bytes ? bounds.max_total_bytes - source_bytes : 0;
        auto expanded = decode_catalog_gzip(compressed, std::min(bounds.max_expanded_bytes, expanded_allowance));
        source_bytes += expanded.size();
        statistics.scanned_bytes += expanded.size();
        raw_size = expanded.size();
        for_lines(expanded, consume);
    } else {
        std::ifstream input(file, std::ios::binary);
        if (!input) fail("catalog_io", "cannot open selected catalog shard");
        std::array<char,8192> buffer{};
        string pending;
        while (input) {
            input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
            const auto got = static_cast<std::size_t>(input.gcount());
            if (got > allowance - raw_size) fail("catalog_limit", "catalog shard exceeds its byte limit");
            raw_size += got;
            source_bytes += got;
            statistics.scanned_bytes += got;
            for (std::size_t i = 0; i < got; ++i) {
                if (buffer[i] == '\n') { consume(pending); pending.clear(); }
                else pending.push_back(buffer[i]);
            }
        }
        if (!input.eof()) fail("catalog_io", "failed while reading selected catalog shard");
        if (!pending.empty()) consume(pending);
    }
    if (raw_size != declared_size) fail("catalog_size", "shard byte count does not match its manifest declaration");
    if (records != declared_count) fail("catalog_count", "shard record count does not match its manifest declaration");
}

void read_directory(const Path& input, const Query& query, const Bounds& bounds,
                    Json& sources, Json& errors, Json& plans, Statistics& statistics, Selection& selection) {
    std::error_code ec;
    const auto root = fs::canonical(input, ec);
    if (ec || !fs::is_directory(root)) fail("catalog_path", "catalog root is not an accessible directory");
    const auto file = checked_file(root, Json("catalog.json"), "manifest");
    const auto bytes = read_bounded(file, bounds.max_manifest_bytes, "catalog manifest");
    auto manifest = parse_json(bytes, "catalog manifest", bounds.max_depth);
    const bool observations = observation_catalog(manifest);
    require_string(manifest, "compression");
    if (manifest.at("compression") != "none" && manifest.at("compression") != "gzip")
        fail("catalog_compression", "unsupported catalog compression");
    if (!manifest.contains("shards") || !manifest.at("shards").is_array()) fail("catalog_schema", "catalog shards must be an array");
    Catalog context;
    context.root = root;
    context.manifest = manifest;
    context.coverage = manifest.value("coverage", Json::object());
    if (!context.coverage.is_object()) fail("catalog_schema", "catalog coverage must be an object");
    add_context(sources, context);
    OfflineCatalogSelection requested;
    if (!query.provider.empty()) requested.provider = query.provider;
    if (!query.id.empty()) requested.coordinate = query.id;
    const auto plan = plan_offline_catalog_query(catalog_offline_index(root, manifest), requested);
    plans.push_back(offline_catalog_plan_json(plan));
    std::set<string> selected_paths(plan.readable_shards.begin(), plan.readable_shards.end());
    selected_paths.insert(plan.missing_shards.begin(), plan.missing_shards.end());
    std::size_t source_bytes = bytes.size(), source_records = 0;
    statistics.scanned_bytes += bytes.size();
    statistics.declared += manifest.at("shards").size();
    for (const auto& shard : manifest.at("shards")) {
        string relative, provider;
        auto checkpoint = selection.checkpoint();
        try {
            require_string(shard, "path");
            relative = u8(relative_path(shard.at("path"), "shard"));
            require_string(shard, "compression");
            if (shard.at("compression") != "none" && shard.at("compression") != "gzip")
                fail("catalog_compression", "unsupported shard compression");
            static_cast<void>(unsigned_field(shard, "recordCount"));
            static_cast<void>(unsigned_field(shard, "uncompressedBytes"));
            if (shard.contains("provider")) { require_string(shard, "provider"); provider = shard.at("provider").get<string>(); }
            if (!query.provider.empty() && shard.contains("provider") && provider != query.provider) {
                ++statistics.skipped_provider;
                continue;
            }
            if (!selected_paths.contains(relative)) { ++statistics.skipped_coordinate; continue; }
            ++statistics.selected;
            read_shard(root, shard, provider, bounds, source_bytes, source_records, statistics, selection, observations);
            selection.flush();
            ++statistics.read;
        } catch (const internal::Failure& error) {
            selection.rollback(std::move(checkpoint));
            ++statistics.failed;
            const bool missing = error.code == "catalog_shard_missing";
            if (missing) ++statistics.missing;
            errors.push_back({{"root", u8(root)}, {"shard", relative}, {"provider", provider},
                {"code", error.code}, {"message", error.what()}, {"status", missing ? "missing" : "failed"}});
            if (error.code == "catalog_limit" || error.code == "catalog_io") break;
        } catch (const std::exception& error) {
            selection.rollback(std::move(checkpoint));
            ++statistics.failed;
            errors.push_back({{"root", u8(root)}, {"shard", relative}, {"provider", provider},
                {"code", "catalog_shard_read"}, {"message", error.what()}, {"status", "failed"}});
        }
    }
}
} // namespace

Json query_catalog_paths(const std::vector<Path>& paths, const Query& query, const Bounds& bounds, const string& snapshot) {
    if (query.operation != "search" && query.operation != "show" && query.operation != "versions" && query.operation != "dependencies")
        fail("unknown_operation", "unsupported native catalog query operation");
    if (paths.empty()) fail("catalog_input_required", "catalog query requires explicit local paths");
    Selection selection(query);
    Json sources = Json::array(), errors = Json::array(), plans = Json::array(), publications = Json::array();
    Statistics statistics;
    bool streamed = false;
    for (const auto& declared_input : paths) {
        auto checkpoint = selection.checkpoint();
        try {
            const auto selected = select_catalog_publication(declared_input, snapshot, bounds);
            const auto& input = selected.path;
            if (!selected.publication.is_null()) publications.push_back(selected.publication);
            if (!snapshot.empty() && selected.publication.is_null()) {
                Json declared;
                if (fs::is_directory(input) && fs::exists(input / "catalog.json")) {
                    const auto file = checked_file(input, Json("catalog.json"), "catalog manifest");
                    declared = parse_json(read_bounded(file, bounds.max_manifest_bytes, "catalog manifest"), "catalog manifest", bounds.max_depth);
                } else declared = load_catalog_input(input, bounds).manifest;
                if (declared.value("snapshotId", string{}) != snapshot)
                    fail("catalog_snapshot_selection", "explicit snapshot does not match the ordinary catalog's declared snapshot ID");
            }
            if (fs::is_directory(input) && fs::exists(input / "catalog.json")) {
                streamed = true;
                read_directory(input, query, bounds, sources, errors, plans, statistics, selection);
            } else {
                auto catalog = load_catalog_input(input, bounds);
                Catalog context;
                context.root = catalog.root;
                context.manifest = catalog.manifest;
                context.coverage = catalog.coverage;
                add_context(sources, context);
                for (const auto& record : catalog.records) selection.add(record);
                selection.flush();
            }
        } catch (const internal::Failure& error) {
            selection.rollback(std::move(checkpoint));
            errors.push_back({{"root", u8(declared_input)}, {"code", error.code}, {"message", error.what()}, {"status", "failed"}});
        } catch (const std::exception& error) {
            selection.rollback(std::move(checkpoint));
            errors.push_back({{"root", u8(declared_input)}, {"code", "catalog_input"}, {"message", error.what()}, {"status", "failed"}});
        }
    }
    selection.flush();
    auto result = query_catalog({selection.best}, query);
    result["sources"] = std::move(sources);
    result["total"] = selection.total;
    result["truncated"] = result.at("returned").get<std::size_t>() < selection.total;
    result["ok"] = errors.empty();
    result["incomplete"] = !errors.empty();
    result["errors"] = std::move(errors);
    result["readMode"] = streamed ? "shard-stream" : "owning-input";
    result["readScope"] = !query.provider.empty() && streamed ? "selected-provider-shards" : "loaded-inputs";
    result["shards"] = statistics.report();
    result["offlinePlans"] = std::move(plans);
    result["publications"] = std::move(publications);
    result["completeness"] = !result.at("ok").get<bool>() ? "partial" :
        result.at("truncated").get<bool>() ? "limited" : streamed ? "complete_for_selected_shards" : "complete_for_loaded_catalogs";
    return result;
}
} // namespace cx::upstream_native
