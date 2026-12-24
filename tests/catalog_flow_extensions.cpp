// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_flow_dispatch.hpp"
#include <cassert>
using namespace cx;
using namespace cx::upstream_native;
namespace {
Json record(const char* id, const char* provider, const char* registry) {
    return {{"format", "cx-upstream-record/1"}, {"id", id}, {"recordSha256", "caller-supplied-opaque-fixture-value"},
        {"identity", {{"provider", provider}, {"registry", registry}, {"name", "same-name"}, {"version", "1.0"}, {"variant", {{"triplet", "declared-local"}}}}},
        {"package", {{"format", "cx-package/1"}, {"name", "same-name"}}}, {"capability", "metadata-only"},
        {"platform_availability", {{"linux", "unknown"}}}};
}
}
int main() {
    Temp arena;
    const auto first = arena.dir / "first.json", second = arena.dir / "second.json";
    const auto view = [](Json record, const char* snapshot) { return Json{{"format", "cx-catalog-view/1"}, {"manifest", {{"snapshotId", snapshot}}},
        {"coverage", {{"status", "observed"}}}, {"records", Json::array({std::move(record)})}}; };
    write(first, view(record("one", "p,one", "r-one"), "s-one").dump());
    write(second, view(record("two", "p-two", "r-two"), "s-two").dump());
    Json request{{"catalogs", Json::array({u8(first), u8(second)})}, {"limit", 10}};
    const auto summary = dispatch_catalog_flow("provider-summary", request);
    assert(summary.at("ok") == true && summary.at("groups").size() == 2 && summary.at("matchingRecords") == 2);
    assert(summary.at("groups")[0].at("versions")[0] == "1.0" && summary.at("groups")[0].at("variants")[0].is_object());
    assert(summary.at("sources").size() == 2 && summary.at("consumptionAllowed") == false);
    auto qualified = request; qualified["provider"] = "p-two";
    const auto one = dispatch_catalog_flow("provider-summary", qualified);
    assert(one.at("groups").size() == 1 && one.at("groups")[0].at("provider") == "p-two" && one.at("groups")[0].at("registry") == "r-two");
    auto bounded = request; bounded["maxRecords"] = 1;
    assert(dispatch_catalog_flow("provider-summary", bounded).at("ok") == false);
    auto csv = request; csv["format"] = "csv";
    const auto exported = dispatch_catalog_flow("local-export", csv);
    assert(exported.at("record_count") == 2 && exported.at("format") == "csv" && exported.at("text").get<string>().find("\"p,one\"") != string::npos);
    auto jsonl = request; jsonl["format"] = "jsonl"; jsonl["limit"] = 1;
    const auto limited = dispatch_catalog_flow("local-export", jsonl);
    assert(limited.at("record_count") == 1 && limited.at("query").at("total") == 2 && limited.at("query").at("truncated") == true);
    const auto line = limited.at("text").get<string>();
    const auto row = Json::parse(line.substr(0, line.find('\n')));
    assert(row.at("provider") == "p,one" && row.at("registry") == "r-one" && row.at("version") == "1.0" && row.at("platform_availability").at("linux") == "unknown");
}
