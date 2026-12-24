// SPDX-License-Identifier: Apache-2.0
#include "catalog_flow.hpp"

#include <cassert>
#include <string>

namespace {
using namespace cx::upstream_native;

Catalog base_catalog() {
    Catalog base;
    base.root = Path("fixture-root");
    base.manifest = Json{{"snapshot", "old-snapshot"},
                         {"snapshot_id", "old-snapshot"},
                         {"sources", Json::array({"fixture"})}};
    base.records = Json::array({
        Json{{"id", "keep"}, {"provider", "alpha"}, {"registry", "one"}, {"name", "kept"}},
        Json{{"id", "change"}, {"provider", "alpha"}, {"registry", "one"}, {"name", "before"}},
        Json{{"id", "remove"}, {"provider", "alpha"}, {"registry", "one"}},
        Json{{"id", "withdraw"}, {"provider", "beta"}, {"registry", "two"}, {"name", "listed"}},
        Json{{"id", "shared-a"}, {"provider", "alpha"}, {"name", "shared"}},
        Json{{"id", "shared-b"}, {"provider", "beta"}, {"name", "shared"}}
    });
    base.coverage = Json{{"snapshot", "old-snapshot"}, {"records", 6}, {"custom", "preserve"}};
    return base;
}

const Json* find_id(const Json& records, const std::string& id) {
    for (const auto& record : records) {
        if (record.value("id", std::string{}) == id) return &record;
    }
    return nullptr;
}

template <class Fn>
bool fails_with(Fn&& fn, const std::string& code) {
    try {
        fn();
    } catch (const cx::internal::Failure& failure) {
        return failure.code == code;
    } catch (...) {
        return false;
    }
    return false;
}

void operations_have_independent_semantics_and_preserve_inputs() {
    const Catalog base = base_catalog();
    const Json base_records_before = base.records;
    const Json base_manifest_before = base.manifest;
    const Json base_coverage_before = base.coverage;
    const Json delta{
        {"added", Json::array({Json{{"id", "new"}, {"provider", "gamma"}, {"registry", "three"}, {"name", "new"}}})},
        {"changed", Json::array({Json{{"id", "change"}, {"provider", "alpha"}, {"registry", "one"}, {"name", "after"}}})},
        {"removed", Json::array({"remove"})},
        {"withdrawn", Json::array({"withdraw"})},
        {"coverage", Json{{"page", 3}}},
        {"sources", Json::array({"fixture-v2"})}
    };
    const Json delta_before = delta;

    const Catalog result = update_catalog(base, delta, "new-snapshot");
    assert(result.root == base.root);
    assert(find_id(result.records, "new") != nullptr);
    assert(find_id(result.records, "remove") == nullptr);
    assert(find_id(result.records, "change") != nullptr);
    assert(find_id(result.records, "change")->at("name") == "after");
    assert(find_id(result.records, "withdraw") != nullptr);
    assert(find_id(result.records, "withdraw")->at("withdrawn") == true);
    assert(find_id(result.records, "withdraw")->at("status") == "withdrawn");
    assert(find_id(result.records, "withdraw")->at("withdrawn_snapshot") == "new-snapshot");
    assert(find_id(result.records, "shared-a") != nullptr);
    assert(find_id(result.records, "shared-b") != nullptr);

    assert(result.manifest.at("snapshot") == "new-snapshot");
    assert(result.manifest.at("snapshot_id") == "new-snapshot");
    assert(result.manifest.at("sources") == Json::array({"fixture-v2"}));
    assert(result.coverage.at("snapshot") == "new-snapshot");
    assert(result.coverage.at("custom") == "preserve");
    assert(result.coverage.at("page") == 3);
    assert(result.coverage.at("total_records") == 6);
    assert(result.coverage.at("active_records") == 5);
    assert(result.coverage.at("withdrawn_records") == 1);
    assert(result.coverage.at("records") == 6);
    assert(result.coverage.at("provider_counts").at("alpha") == 3);
    assert(result.coverage.at("provider_counts").at("beta") == 1);
    assert(result.coverage.at("provider_counts").at("gamma") == 1);
    assert(result.coverage.at("delta") == Json{{"added", 1}, {"changed", 1}, {"removed", 1}, {"withdrawn", 1}});
    assert(result.manifest.at("coverage") == result.coverage);

    assert(base.records == base_records_before);
    assert(base.manifest == base_manifest_before);
    assert(base.coverage == base_coverage_before);
    assert(delta == delta_before);
}

void removal_and_withdrawal_have_distinct_results() {
    Catalog base;
    base.records = Json::array({
        Json{{"id", "remove-me"}, {"provider", "p"}},
        Json{{"id", "withdraw-me"}, {"provider", "p"}}
    });
    base.manifest = Json{{"withdrawn", Json::array({"previously-withdrawn"})}};

    const Catalog result = update_catalog(
        base,
        Json{{"removed", Json::array({"remove-me"})}, {"withdrawn", Json::array({"withdraw-me"})}},
        "snapshot-2");
    assert(find_id(result.records, "remove-me") == nullptr);
    assert(find_id(result.records, "withdraw-me") != nullptr);
    assert(find_id(result.records, "withdraw-me")->at("withdrawn") == true);
    assert(result.manifest.at("withdrawn") == Json::array({"previously-withdrawn", "withdraw-me"}));
    assert(result.coverage.at("total_records") == 1);
    assert(result.coverage.at("active_records") == 0);
    assert(result.coverage.at("withdrawn_records") == 2);
}

void duplicate_missing_and_conflicting_ids_are_rejected() {
    const Catalog base = base_catalog();
    assert(fails_with([&] {
        update_catalog(base, Json{{"added", Json::array({Json{{"id", "x"}}, Json{{"id", "x"}}})}}, "s");
    }, "catalog_update_duplicate"));
    assert(fails_with([&] {
        update_catalog(base, Json{{"added", Json::array({Json{{"name", "missing"}}})}}, "s");
    }, "catalog_invalid_record"));
    assert(fails_with([&] {
        update_catalog(base, Json{{"changed", Json::array({Json{{"id", "absent"}}})}}, "s");
    }, "catalog_update_absent"));
    assert(fails_with([&] {
        update_catalog(base, Json{{"removed", Json::array({"keep"})}, {"withdrawn", Json::array({"keep"})}}, "s");
    }, "catalog_update_conflict"));
    assert(fails_with([&] { update_catalog(base, Json::object(), "   "); }, "catalog_update_invalid_snapshot"));
}

void same_name_from_different_providers_remains_distinct() {
    Catalog base;
    base.records = Json::array({
        Json{{"id", "a"}, {"provider", "one"}, {"name", "pkg"}},
        Json{{"id", "b"}, {"provider", "two"}, {"name", "pkg"}}
    });
    const Catalog result = update_catalog(base, Json{{"removed", Json::array({"a"})}}, "s");
    assert(result.records.size() == 1);
    assert(result.records[0].at("id") == "b");
    assert(result.coverage.at("provider_counts").at("two") == 1);
}

void record_and_byte_budgets_are_enforced() {
    Catalog base;
    base.records = Json::array({Json{{"id", "keep"}}});
    Bounds count_bounds;
    count_bounds.max_records = 1;
    assert(fails_with([&] {
        update_catalog(base, Json{{"added", Json::array({Json{{"id", "new"}}})}}, "s", count_bounds);
    }, "catalog_bounds_exceeded"));

    Bounds byte_bounds;
    byte_bounds.max_expanded_bytes = 4;
    assert(fails_with([&] { update_catalog(base, Json::object(), "s", byte_bounds); }, "catalog_bounds_exceeded"));
}
} // namespace

int main() {
    operations_have_independent_semantics_and_preserve_inputs();
    removal_and_withdrawal_have_distinct_results();
    duplicate_missing_and_conflicting_ids_are_rejected();
    same_name_from_different_providers_remains_distinct();
    record_and_byte_budgets_are_enforced();
}
