// SPDX-License-Identifier: Apache-2.0
// Read-only driver for the production project manifest loader.
#include "manifest.hpp"
#include "manifest_schema_detail.hpp"
#include "project_model_work.hpp"
#include <cstdio>

using namespace cx;
namespace {
Json inspect(const Path &folder) {
    ProjectModelScope scope(true);
    const auto raw = read_manifest(folder);
    const auto &work = scope.work();
    if (read_manifest(folder / ".") != raw || work.manifestReads != 1 || work.manifestReuses != 1)
        fail("test", "manifest snapshot was not reused");
    const auto source = folder / "cx.toml";
    const bool workspace = raw.contains("workspace");
    const auto config = check_manifest(raw, source, workspace);
    const auto doc = manifest_document(config, workspace);
    if (check_manifest(doc, source, workspace) != config)
        fail("test", "manifest projection did not round trip");
    return {{"config", config}, {"document", doc}, {"workspace", workspace},
            {"manifestBytes", work.manifestBytes}, {"manifestFiles", work.manifestFiles},
            {"manifestReads", work.manifestReads}, {"manifestReuses", work.manifestReuses}};
}

void patterns(const Json &node, const Json &inputs, Json &matches) {
    if (!node.is_structured())
        return;
    if (node.contains("pattern") && node.at("pattern").is_string()) {
        const auto &p = node.at("pattern").get_ref<const string &>();
        if (!matches.contains(p)) {
            string results;
            for (const auto &value : inputs)
                results += manifest_detail::matches_pattern(p, value.get_ref<const string &>()) ? '1' : '0';
            matches[p] = results;
        }
    }
    for (const auto &child : node)
        patterns(child, inputs, matches);
}

Json run(const string &op, const Path &p) {
    if (op == "patterns") {
        const auto inputs = Json::parse(read_manifest_text(p), nullptr, false);
        if (!inputs.is_array())
            fail("test", "expected an array of pattern inputs");
        for (const auto &value : inputs)
            if (!value.is_string())
                fail("test", "expected string pattern inputs");
        Json matches = Json::object();
        patterns(manifest_schema(), inputs, matches);
        return matches;
    }
    if (op == "locations")
        return toml_locations(p, ".");
    if (op == "read")
        return read_manifest_text(p).size();
    if (op == "files") {
        auto files = Json::array();
        for (const auto &file : manifest_files(p))
            files.push_back(u8(file));
        return files;
    }
    return inspect(p);
}
}

int main(int argc, char **argv) {
    if (argc < 3)
        return 2;
    const string op = argv[1];
    if (op != "inspect" && op != "locations" && op != "read" && op != "files" && op != "patterns")
        return 2;
    bool success = true;
    for (int i = 2; i < argc; ++i) {
        Json row = {{"path", argv[i]}};
        try {
            auto value = run(op, path(argv[i]));
            row["result"] = std::move(value);
        } catch (const ManifestProblem &error) {
            row["error"] = error.diagnostic;
            success = false;
        } catch (const internal::Failure &error) {
            row["error"] = {{"code", error.code}, {"message", error.what()}};
            success = false;
        }
        const auto line = row.dump() + "\n";
        if (std::fwrite(line.data(), 1, line.size(), stdout) != line.size())
            return 3;
    }
    return std::fflush(stdout) ? 3 : success ? 0 : 1;
}
