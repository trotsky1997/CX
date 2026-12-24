// SPDX-License-Identifier: Apache-2.0
#include "native_catalog.hpp"
#include "native_catalog_extensions.hpp"
#include "catalog_flow_dispatch.hpp"
#include "catalog_history.hpp"
#include "catalog_shard_reader.hpp"

#include <algorithm>
#include <iostream>
#include <limits>
#include <sstream>

namespace cx::upstream_native {
namespace {

std::string display(const Json &value, const char *key, std::string fallback = {}) {
    if (!value.is_object()) return fallback;
    auto it = value.find(key);
    if (it == value.end() || it->is_null()) return fallback;
    if (it->is_string()) return it->get<std::string>();
    return it->dump();
}

std::string identity_text(const Json &record) {
    const Json identity = record.value("identity", Json::object());
    std::string name = display(identity, "name", "(unnamed)");
    std::string version = display(identity, "version");
    return version.empty() ? name : name + " " + version;
}

void print_record(const Json &record, bool include_package) {
    std::cout << identity_text(record);
    const Json identity = record.value("identity", Json::object());
    const auto provider = display(identity, "provider");
    const auto registry = display(identity, "registry");
    const auto id = display(record, "id");
    const auto capability = display(record, "capability");
    if (!provider.empty()) std::cout << "  provider=" << provider;
    if (!registry.empty()) std::cout << "  registry=" << registry;
    if (!id.empty()) std::cout << "  id=" << id;
    if (!capability.empty()) std::cout << "  capability=" << capability;
    std::cout << '\n';
    if (include_package && record.contains("package"))
        std::cout << "  package: " << record.at("package").dump(2) << '\n';
}

std::vector<Catalog> load_inputs(const Options &options) {
    std::vector<Path> paths;
    paths.reserve(options.catalog_inputs.size());
    for (const auto &input : options.catalog_inputs) paths.emplace_back(input);
    if (paths.empty() && !options.catalog_store.empty())
        paths = stored_catalogs(Path(options.catalog_store));

    std::vector<Catalog> catalogs;
    catalogs.reserve(paths.size());
    for (const auto &p : paths) catalogs.push_back(load_catalog_input(p));
    return catalogs;
}

void emit_json(const Json &value) { std::cout << value.dump(2) << '\n'; }

} // namespace

int catalog_command(const Options &options) {
    const std::string operation = options.catalog_operation.empty()
        ? std::string("search") : options.catalog_operation;

    if (operation == "history") {
        if (options.catalog_request.empty()) fail("catalog-history", "history requires an ordered local --request JSON file");
        auto request = Json::parse(read(path(options.catalog_request)), nullptr, false);
        if (!request.is_object() || !request.contains("observations") || !request["observations"].is_array())
            fail("catalog-history", "observations must be an array");
        const auto base = fs::absolute(path(options.catalog_request)).parent_path();
        std::vector<CatalogHistoryObservation> observations;
        for (const auto& item : request["observations"]) {
            if (!item.is_object()) fail("catalog-history", "history observation must be an object");
            const auto file = item.value("from", string{});
            if (file.empty()) fail("catalog-history", "each observation requires a local view file");
            const auto source = path(file).is_absolute() ? path(file) : base / path(file);
            if (!fs::is_regular_file(source) || fs::file_size(source) > Bounds{}.max_total_bytes)
                fail("catalog-history", "invalid or oversized local history view");
            const auto view = Json::parse(read(source), nullptr, false);
            if (!view.is_object() || view.value("format", string{}) != "cx-catalog-view/1" ||
                !view.contains("records") || !view["records"].is_array())
                fail("catalog-history", "expected a local cx-catalog-view/1 document");
            CollectionResult result;
            result.records = view["records"];
            result.coverage = view.value("coverage", Json::object());
            result.issues = view.value("issues", Json::array());
            const bool complete = item.value("complete", false) && result.coverage.value("complete", false);
            observations.push_back({std::move(result), item.value("scope", string{}), item.value("observedAt", string{}), complete});
        }
        auto result = catalog_history(observations);
        if (!options.out.empty()) write(path(options.out), result.dump(2) + "\n");
        emit_json(result);
        return 0;
    }

    if (is_catalog_flow(operation)) {
        Json result = dispatch_catalog_flow(operation, catalog_flow_request(options));
        if (operation == "local-export") {
            const auto content = result.at("text").get<string>();
            if (!options.out.empty()) write(path(options.out), content);
            if (options.json) emit_json(result); else std::cout << content;
            return 0;
        }
        if (!options.out.empty() && operation != "publish" && operation != "publish-local" && operation != "sync-local" && operation != "index" && operation != "index-update" && operation != "shards" && operation != "resume-page" && operation != "snapshot-delta")
            write(path(options.out), result.dump(2) + "\n");
        emit_json(result);
        return result.is_object() && !result.value("ok", true) ? 1 : 0;
    }

    if (operation == "import") {
        if (options.source.empty()) fail("catalog_source_required", "catalog import requires --from");
        if (options.catalog_store.empty()) fail("catalog_store_required", "catalog import requires --store");
        StoreOptions store_options;
        store_options.replace = options.force;
        Json result = import_catalog(Path(options.source), Path(options.catalog_store), store_options);
        if (options.json) emit_json(result);
        else std::cout << "Imported catalog into " << u8(Path(options.catalog_store)) << '\n';
        return 0;
    }

    if (operation == "list") {
        if (options.catalog_store.empty()) fail("catalog_store_required", "catalog list requires --store");
        Json result = inspect_store(Path(options.catalog_store));
        if (options.json) emit_json(result);
        else if (result.is_array()) {
            for (const auto &item : result) std::cout << item.dump() << '\n';
        } else {
            std::cout << result.dump(2) << '\n';
        }
        return 0;
    }

    Query query;
    query.operation = operation;
    query.text = options.query;
    query.name = options.catalog_name.empty() ? options.arg : options.catalog_name;
    query.provider = options.catalog_provider;
    query.registry = options.catalog_registry;
    query.version = options.catalog_version;
    query.id = options.catalog_id;
    query.role = options.catalog_role;
    query.limit = options.catalog_limit > 0 ? static_cast<std::size_t>(options.catalog_limit)
                                         : std::numeric_limits<std::size_t>::max();
    query.include_package = options.catalog_include_package;

    Json result;
    if (operation == "search" || operation == "show" || operation == "versions" || operation == "dependencies") {
        result = query_catalog_paths(catalog_input_paths(options), query, {}, options.catalog_snapshot);
    } else {
      auto catalogs = load_inputs(options);
      if (catalogs.empty()) fail("catalog_input_required", "catalog query requires one or more --catalog paths or --store");
      if (operation == "diff") {
        if (catalogs.size() != 2)
            fail("catalog_input_required", "catalog diff requires exactly two --catalog paths");
        result = diff_catalogs(catalogs[0], catalogs[1], query.limit);
    } else if (operation == "dependents") {
        result = catalog_dependents(catalogs, query);
    } else if (operation == "exports") {
        result = catalog_exports(catalogs, query);
      } else {
        result = query_catalog(catalogs, query);
      }
    }
    if (!options.out.empty()) write(path(options.out), result.dump(2) + "\n");
    if (options.json) {
        emit_json(result);
    } else if (result.is_array()) {
        for (const auto &record : result) print_record(record, query.include_package);
        if (result.empty()) std::cout << "No matching records.\n";
    } else if (result.is_object() && result.contains("records") && result.at("records").is_array()) {
        for (const auto &record : result.at("records")) print_record(record, query.include_package);
        if (result.at("records").empty()) std::cout << "No matching records.\n";
    } else {
        std::cout << result.dump(2) << '\n';
    }
    if (!options.json && result.is_object() && !result.value("ok", true))
        std::cerr << result.value("errors", Json::array()).dump(2) << '\n';
    return result.is_object() && !result.value("ok", true) ? 1 : 0;
}

} // namespace cx::upstream_native
