// SPDX-License-Identifier: Apache-2.0
#include "catalog_collection_bundle.hpp"
#include "catalog_collect.hpp"
#include "catalog_aliases.hpp"
#include <set>
namespace cx::upstream_native {
Json collect_catalog_snapshot_bundle(const Json& request) {
    if (!request.is_object() || !request.contains("requests") || !request.at("requests").is_array() ||
        request.at("requests").empty() || request.at("requests").size() > 256) fail("catalog-collect-bundle", "bundle needs 1 to 256 explicit local collection requests");
    const Bounds bounds;
    Json records = Json::array(), issues = Json::array(), sources = Json::array();
    std::set<string> ids; AliasDocument aliases;
    bool input_complete = true, upstream_complete = true;
    std::size_t index = 0, bytes = 0, successful = 0, partial = 0, failed = 0;
    for (const auto& member : request.at("requests")) {
        string id = "request-" + std::to_string(index);
        const auto text = [&](const char* field) { return member.is_object() && member.contains(field) && member.at(field).is_string() ? member.at(field).get<string>() : string{}; };
        const auto provider = text("provider"), registry = text("registry"), snapshot = text("snapshot");
        try {
            if (!member.is_object()) throw std::invalid_argument("collection member must be an object");
            const auto location = text("source");
            if (location.empty() || location.find('\0') != string::npos || location.find("://") != string::npos || location.starts_with("//") || location.starts_with("\\\\"))
                throw std::invalid_argument("bundle members require explicit local source paths");
            id = member.value("id", id + ":" + provider + ":" + registry);
            if (id.empty() || id.size() > 4096 || id.find('\0') != string::npos || ids.contains(id)) throw std::invalid_argument("bundle member source IDs must be bounded and unique");
            auto collected = collect_catalog_snapshot(member);
            AliasDocument member_aliases;
            if (collected.at("manifest").contains("aliases")) member_aliases = parse_catalog_aliases(collected.at("manifest").at("aliases").dump());
            const auto member_bytes = collected.dump().size();
            if (collected.at("records").size() > bounds.max_records - records.size() || member_bytes > bounds.max_total_bytes - bytes)
                throw std::length_error("combined collection exceeds the requested input record/byte budget");
            bytes += member_bytes; ids.insert(id);
            const auto& coverage = collected.at("coverage");
            const bool succeeded = collected.at("issues").empty() && coverage.value("completeForInput", true);
            const bool complete = coverage.value("complete", false) && succeeded;
            if (succeeded) ++successful; else ++partial;
            Json source = collected.at("manifest").at("sources").at(0);
            source["id"] = id; source["requestIndex"] = index; source["status"] = succeeded ? "collected" : "partial";
            source["complete"] = complete; source["completeForInput"] = succeeded;
            source["records"] = collected.at("records").size(); source["issues"] = collected.at("issues").size();
            sources.push_back(std::move(source));
            for (auto record : collected.at("records")) { record["sourceIds"] = Json::array({id}); records.push_back(std::move(record)); }
            for (auto issue : collected.at("issues")) {
                if (issue.contains("source")) issue["sourcePath"] = issue.at("source");
                issue["source"] = id; issue["requestIndex"] = index; issues.push_back(std::move(issue));
            }
            aliases.aliases.insert(aliases.aliases.end(), member_aliases.aliases.begin(), member_aliases.aliases.end());
            input_complete = input_complete && succeeded; upstream_complete = upstream_complete && complete;
        } catch (const std::exception& failure) {
            ++failed;
            id = "failed-request-" + std::to_string(index);
            for (std::size_t suffix = 0; ids.contains(id); ++suffix) id = "failed-request-" + std::to_string(index) + "-" + std::to_string(suffix);
            ids.insert(id);
            Json issue{{"source", id}, {"code", "collection-failed"}, {"message", failure.what()}, {"requestIndex", index}};
            Json coverage{{"provider", provider}, {"registry", registry}, {"snapshot", snapshot}, {"scope", text("scope")},
                {"complete", false}, {"completeForInput", false}, {"failed", true}, {"failure", failure.what()}};
            sources.push_back({{"id", id}, {"provider", provider}, {"registry", registry}, {"snapshot", {{"identity", snapshot}}},
                {"coverage", coverage}, {"status", "failed"}, {"complete", false}, {"records", 0}, {"issues", 1}, {"requestIndex", index}});
            issues.push_back(std::move(issue)); input_complete = upstream_complete = false;
        }
        ++index;
    }
    Json coverage{{"complete", upstream_complete}, {"completeForInput", input_complete}, {"requestedSources", index},
        {"declaredSources", sources.size()}, {"collectedSources", successful + partial}, {"successfulSources", successful}, {"partialSources", partial}, {"failedSources", failed},
        {"recordCount", records.size()}, {"issueCount", issues.size()}, {"inputScopeOnly", true}, {"scope", "declared-source-union"}};
    Json manifest{{"format", "cx-upstream-catalog/1"}, {"viewOnly", true}, {"sources", sources}, {"collectionIssues", issues}, {"coverage", coverage}};
    if (request.contains("snapshot")) manifest["snapshotId"] = request.at("snapshot");
    if (!aliases.aliases.empty()) manifest["aliases"] = describe_catalog_aliases(aliases);
    return {{"format", "cx-catalog-view/1"}, {"ok", input_complete}, {"manifest", std::move(manifest)}, {"coverage", std::move(coverage)},
        {"issues", std::move(issues)}, {"records", std::move(records)}, {"materialized", false}, {"consumptionAllowed", false}};
}
}
