// SPDX-License-Identifier: Apache-2.0
#include "catalog_resume_page.hpp"
#include "catalog_resume_cursor.hpp"
#include "catalog_shard_reader.hpp"
#include "catalog_read_detail.hpp"
#include <algorithm>
#include <cctype>
#include <limits>
namespace cx::upstream_native {
namespace {
Path local(const Path& value, const char* field) {
    const auto spelling = u8(value);
    if (spelling.empty() || spelling.find('\0') != string::npos || spelling.find("://") != string::npos ||
        spelling.starts_with("//") || spelling.starts_with("\\\\") || (value.has_root_name() && !value.is_absolute()))
        fail("catalog_resume", string(field) + " requires an explicit local path");
    return fs::absolute(value).lexically_normal();
}
string key(const Path& file) {
    auto value = u8(file);
#ifdef _WIN32
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
#endif
    return value;
}
void output_boundary(const Path& output, const std::vector<Path>& inputs) {
    const auto destination = key(fs::weakly_canonical(output));
    for (const auto& input : inputs) {
        const auto source = key(fs::weakly_canonical(input));
        if (source == destination || (fs::is_directory(input) && destination.starts_with(source + "/")))
            fail("catalog_resume_destination", "cursor and page destinations must be outside their catalog input paths");
    }
    if (fs::is_symlink(output) || (fs::exists(output) && !fs::is_regular_file(output)))
        fail("catalog_resume_destination", "cursor and page destinations must be ordinary local files");
}
Json query_scope(const Query& query, const std::vector<Path>& paths) {
    Json files = Json::array(); for (const auto& file : paths) files.push_back(u8(file));
    return {{"catalogs", files}, {"provider", query.provider}, {"registry", query.registry}, {"name", query.name},
        {"version", query.version}, {"id", query.id}, {"role", query.role}, {"text", query.text},
        {"includePackage", query.include_package}, {"pageSize", query.limit}};
}
void save(const Path& file, const Json& value) {
    fs::create_directories(file.parent_path()); write(file, value.dump(2) + "\n");
}
}
Json catalog_resume_page(const std::vector<Path>& inputs, const CatalogResumePageOptions& options) try {
    if (inputs.empty() || inputs.size() > 256 || options.query.provider.empty()) fail("catalog_resume", "resume-page requires local catalogs and an explicit provider");
    if (options.query.operation != "search" && options.query.operation != "show") fail("catalog_resume", "resume-page emits native record search/show pages");
    if (!options.query.limit || options.query.limit > 10000) fail("catalog_resume", "resume-page page size must be between 1 and 10000");
    std::vector<Path> paths; for (const auto& input : inputs) paths.push_back(local(input, "catalog"));
    const auto state_file = local(options.state, "state"), output = local(options.destination, "destination");
    if (key(state_file) == key(output)) fail("catalog_resume_destination", "cursor and page must use different files");
    output_boundary(state_file, paths); output_boundary(output, paths);
    const auto scope = query_scope(options.query, paths);
    CatalogResumeCursor cursor;
    Json previous = Json::object();
    if (fs::exists(state_file) && !options.reset) {
        previous = catalog_read_detail::parse_json(catalog_read_detail::read_bounded(state_file, 8u*1024u*1024u, "resume cursor"), "resume cursor", 64);
        if (previous.value("format", string{}) != "cx-catalog-query-resume/1" || previous.value("scope", Json{}) != scope)
            fail("catalog_resume_scope", "cursor query/page size differs; use an explicit reset to start a different scope");
        cursor = CatalogResumeCursor::from_json(previous.at("cursor"));
    }
    const auto provider = options.query.provider;
    std::uint64_t page = 0, record = 0;
    if (cursor.contains(provider)) { page = cursor.state(provider).page; record = cursor.state(provider).record; }
    const auto size = options.query.limit;
    if (record >= size || page > options.bounds.max_records / size) fail("catalog_resume_position", "cursor position exceeds the bounded local query range");
    const auto offset = page*size + record;
    const auto remaining = size-record;
    const bool already_complete = cursor.contains(provider) && cursor.state(provider).complete;
    if (!already_complete && (offset > options.bounds.max_records || remaining > options.bounds.max_records-offset))
        fail("catalog_resume_position", "resume-page retained prefix exceeds the configured record budget");
    auto query = options.query; query.operation = "search"; query.limit = already_complete ? 1 : static_cast<std::size_t>(offset+remaining);
    const auto found = query_catalog_paths(paths, query, options.bounds);
    const auto sources = found.at("sources");
    if (sources.empty()) return {{"format", "cx-catalog-resume-result/1"}, {"ok", false}, {"pageWritten", false}, {"stateWritten", false}, {"query", found}};
    if (options.snapshot.empty()) for (const auto& source : sources) {
        if (!source.contains("snapshotId") || !source.at("snapshotId").is_string() || source.at("snapshotId").get_ref<const string&>().empty())
            fail("catalog_resume_snapshot", "resume-page requires declared snapshot identities or an explicit --snapshot for immutable local inputs");
    }
    const auto binding = Json{{"sources", sources}, {"callerSnapshot", options.snapshot}};
    const auto snapshot = binding.dump(); // owning native metadata, not a digest
    if (options.reset) cursor.reset(provider, snapshot); else cursor.bind(provider, snapshot);
    if (cursor.state(provider).failed) cursor.resume(provider, snapshot);
    auto envelope = [&] { return Json{{"format", "cx-catalog-query-resume/1"}, {"scope", scope}, {"sourceBinding", binding}, {"cursor", cursor.to_json()}}; };
    if (cursor.state(provider).complete) return {{"format", "cx-catalog-resume-result/1"}, {"ok", found.value("ok", false)}, {"complete", true}, {"pageWritten", false}, {"stateWritten", false}, {"cursor", cursor.to_json()}, {"query", found}};
    if (!found.value("ok", false)) {
        cursor.mark_failed(provider, "selected local catalog query is partial"); save(state_file, envelope());
        return {{"format", "cx-catalog-resume-result/1"}, {"ok", false}, {"pageWritten", false}, {"stateWritten", true},
            {"query", found}, {"cursor", cursor.to_json()}, {"consumptionAllowed", false}};
    }
    if (fs::exists(output) && !options.replace) fail("catalog_resume_destination", "page destination exists; explicit replacement is required");
    Json records = Json::array();
    const auto& candidates = found.at("records");
    for (std::size_t i = static_cast<std::size_t>(std::min<std::uint64_t>(offset, candidates.size())); i < candidates.size(); ++i) records.push_back(candidates[i]);
    const auto count = records.size(), total = found.at("total").get<std::size_t>();
    const bool complete = offset+count >= total;
    Json result{{"format", "cx-catalog-resume-page/1"}, {"scope", scope}, {"sourceBinding", binding}, {"page", page}, {"offset", offset},
        {"total", total}, {"records", records}, {"returned", count}, {"complete", complete}, {"consumptionAllowed", false}};
    save(output, result);
    for (std::size_t i = 0; i < count; ++i) cursor.acknowledge_record(provider);
    cursor.advance_page(provider, record+count);
    if (complete) cursor.finish(provider);
    save(state_file, envelope());
    return {{"format", "cx-catalog-resume-result/1"}, {"ok", true}, {"pageWritten", true}, {"stateWritten", true},
        {"pageFile", u8(output)}, {"stateFile", u8(state_file)}, {"page", result}, {"cursor", cursor.to_json()}, {"complete", complete}, {"consumptionAllowed", false}};
} catch (const internal::Failure&) { throw; }
  catch (const std::exception& error) { fail("catalog_resume", "resume cursor " + u8(options.state) + ": " + error.what());
}
}
