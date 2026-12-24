// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_offline_query_plan.hpp"

#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace cx::upstream_native;

void require(bool condition, const char* message) {
    if (!condition)
        throw std::runtime_error(message);
}

template<class F>
void require_invalid(F action) {
    try {
        action();
    } catch (const std::invalid_argument&) {
        return;
    }
    throw std::runtime_error("expected invalid_argument");
}

OfflineCatalogIndex fixture() {
    return {"snapshot-1", {
        {"b.jsonl", "alpha", {"alpha/pkg@2"}, true, false},
        {"a.jsonl", "alpha", {"alpha/pkg@1"}, true, true},
        {"c.jsonl", "beta", {"beta/pkg@1"}, true, false},
        {"d.jsonl", std::nullopt, {}, false, true},
        {"e.jsonl", "alpha", {}, false, false}
    }};
}

void test_provider_selection() {
    auto plan = plan_offline_catalog_query(fixture(), {"alpha", std::nullopt});
    require(plan.readable_shards == std::vector<std::string>{"a.jsonl", "d.jsonl"},
            "provider selection must retain unknown labels");
    require(plan.missing_shards == std::vector<std::string>{"b.jsonl", "e.jsonl"},
            "missing matching shards must be reported");
    require(!plan.complete(), "missing shards make the plan incomplete");
}

void test_coordinate_selection() {
    auto plan = plan_offline_catalog_query(fixture(), {"alpha", "alpha/pkg@1"});
    require(plan.readable_shards == std::vector<std::string>{"a.jsonl", "d.jsonl"},
            "complete coordinate metadata must exclude unrelated shards");
    require(plan.missing_shards == std::vector<std::string>{"e.jsonl"},
            "incomplete coordinate metadata must remain a candidate");
    auto missing = plan_offline_catalog_query(fixture(), {"alpha", "alpha/pkg@2"});
    require(missing.missing_shards == std::vector<std::string>{"b.jsonl", "e.jsonl"},
            "missing coordinate shard must be reported");
}

void test_full_and_empty_selection() {
    auto plan = plan_offline_catalog_query(fixture());
    require(plan.readable_shards == std::vector<std::string>{"a.jsonl", "d.jsonl"},
            "full query must select all readable shards");
    require(plan.missing_shards == std::vector<std::string>{"b.jsonl", "c.jsonl", "e.jsonl"},
            "full query must report all missing shards");
    auto empty = plan_offline_catalog_query({"empty-snapshot", {}});
    require(empty.complete() && empty.readable_shards.empty(), "empty catalog");
}

void test_scope_identity() {
    auto index = fixture();
    auto a = plan_offline_catalog_query(index, {"alpha", "alpha/pkg@1"});
    auto b = plan_offline_catalog_query(index, {"alpha", "alpha/pkg@2"});
    require(a.scope != b.scope, "coordinates must distinguish scopes");
    index.catalog_identity = "snapshot-2";
    auto c = plan_offline_catalog_query(index, {"alpha", "alpha/pkg@1"});
    require(a.scope != c.scope, "snapshots must distinguish scopes");
    require(a.scope == plan_offline_catalog_query(fixture(), {"alpha", "alpha/pkg@1"}).scope,
            "equal queries on the same snapshot must have equal scopes");
}

void test_invalid_metadata() {
    require_invalid([] { plan_offline_catalog_query({"", {}}); });
    require_invalid([] { plan_offline_catalog_query(fixture(), {"", std::nullopt}); });
    auto index = fixture();
    index.shards.push_back(index.shards.front());
    require_invalid([&] { plan_offline_catalog_query(index); });
    index = fixture();
    index.shards.front().path.clear();
    require_invalid([&] { plan_offline_catalog_query(index); });
    index = fixture();
    index.shards.front().coordinates.push_back("");
    require_invalid([&] { plan_offline_catalog_query(index); });
}
} // namespace

int main() {
    test_provider_selection();
    test_coordinate_selection();
    test_full_and_empty_selection();
    test_scope_identity();
    test_invalid_metadata();
}
