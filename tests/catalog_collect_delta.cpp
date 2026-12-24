// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect_delta.hpp"

#include <cassert>

using namespace cx::upstream_native;
using cx::Json;

namespace {

Json conda_record(const char* id, const char* subdir, const char* filename) {
    return Json{
        {"id", id},
        {"identity", {
            {"provider", "conda"},
            {"registry", "demo"},
            {"revision", {{"subdir", subdir}, {"filename", filename}, {"format", "conda"},
                          {"build", "0"}, {"build_number", 0}}},
        }},
        {"observed", {{"snapshot", "s1"}}},
    };
}

Json conda_coverage(bool complete, const char* snapshot) {
    return Json{
        {"provider", "conda"}, {"registry", "demo"}, {"scope", "registry:demo"},
        {"complete", complete}, {"snapshot", snapshot},
        {"platforms", Json::array({Json{{"subdir", "linux-64"},
                                        {"sourcePath", "linux-64/repodata.json"}, {"partial", !complete}}})},
        {"removed", Json::array()},
    };
}

} // namespace

int main() {
    CollectionResult before;
    before.coverage = {{"scope", "registry:demo"}, {"complete", true}, {"snapshot", "s1"}};
    before.records = Json::array({
        Json{{"id", "same"}, {"version", "1"}},
        Json{{"id", "edit"}, {"version", "1"}},
        Json{{"id", "gone"}, {"version", "1"}},
    });
    CollectionResult after;
    after.coverage = {{"scope", "registry:demo"}, {"complete", true}, {"snapshot", "s2"}};
    after.records = Json::array({
        Json{{"id", "same"}, {"version", "1"}},
        Json{{"id", "edit"}, {"version", "2"}},
        Json{{"id", "new"}, {"version", "1"}},
    });
    const Json delta = collection_delta(before, after);
    assert(delta["added"].size() == 1 && delta["added"][0]["id"] == "new");
    assert(delta["changed"].size() == 1 && delta["changed"][0]["id"] == "edit");
    assert(delta["removed"].empty());
    assert(delta["withdrawn"].size() == 1 && delta["withdrawn"][0] == "gone");
    assert(delta["sources"]["previous_snapshot"] == "s1");
    assert(delta["sources"]["current_snapshot"] == "s2");
    after.coverage["complete"] = false;
    const Json incomplete = collection_delta(before, after);
    assert(incomplete["withdrawn"].empty());
    assert(incomplete["sources"]["previous_snapshot"] == "s1");
    assert(incomplete["sources"]["current_snapshot"] == "s2");

    CollectionResult prior;
    prior.coverage = conda_coverage(true, "s1");
    prior.records = Json::array({
        conda_record("removed", "linux-64", "a-1-0.conda"),
        conda_record("present", "linux-64", "b-1-0.conda"),
        conda_record("other-platform", "osx-64", "a-1-0.conda"),
        conda_record("missing", "linux-64", "c-1-0.conda"),
    });
    CollectionResult next;
    next.coverage = conda_coverage(false, "s2");
    next.coverage["removed"] = Json::array({
        Json{{"subdir", "linux-64"}, {"filename", "a-1-0.conda"}, {"sourcePath", "linux-64/repodata.json"}},
        Json{{"subdir", "linux-64"}, {"filename", "a-1-0.conda"}, {"sourcePath", "linux-64/repodata.json"}},
        Json{{"subdir", "linux-64"}, {"filename", "b-1-0.conda"}, {"sourcePath", "linux-64/repodata.json"}},
        Json{{"filename", "c-1-0.conda"}},
        Json("invalid"),
    });
    next.records = Json::array({conda_record("present", "linux-64", "b-1-0.conda")});
    next.records[0]["observed"]["snapshot"] = "s2";
    const Json partial = collection_delta(prior, next);
    assert(partial["removed"] == Json::array({"removed"}));
    assert(partial["withdrawn"].empty());
    assert(partial["changed"].empty());
    assert(partial["coverage"]["removed"] == next.coverage["removed"]);

    next.coverage["complete"] = true;
    const Json full = collection_delta(prior, next);
    assert(full["removed"] == Json::array({"removed"}));
    assert(full["withdrawn"] == Json::array({"missing", "other-platform"}));

    for (const char* field : {"provider", "registry", "scope"}) {
        CollectionResult unrelated = next;
        unrelated.coverage[field] = "different";
        const Json mismatch = collection_delta(prior, unrelated);
        assert(mismatch["removed"].empty());
        assert(mismatch["withdrawn"].empty());
    }

    // A current record with the same file identity also prevents removal
    // when its stable ID differs from the prior record's ID.
    next.records.push_back(conda_record("replacement", "linux-64", "a-1-0.conda"));
    next.coverage["complete"] = false;
    const Json still_present = collection_delta(prior, next);
    assert(still_present["removed"].empty());
    assert(still_present["withdrawn"].empty());
    return 0;
}
