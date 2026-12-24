// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_resume_page.hpp"
#include "../src/catalog_flow_dispatch.hpp"
#include <cassert>
using namespace cx;
using namespace cx::upstream_native;
namespace {
Json record(const char* id, const char* provider) {
    return {{"format", "cx-upstream-record/1"}, {"id", id}, {"recordSha256", "opaque-fixture-value"},
        {"identity", {{"provider", provider}, {"registry", "r"}, {"name", id}, {"version", "1"}}},
        {"package", {{"format", "cx-package/1"}, {"name", id}}}, {"capability", "metadata-only"}};
}
template<class Work> void rejects(Work work) {
    bool rejected = false; try { work(); } catch (const internal::Failure&) { rejected = true; } assert(rejected);
}
}
int main() {
    Temp arena;
    const auto input = arena.dir / "catalog.json", cursor = arena.dir / "cursor.json";
    Json view{{"format", "cx-catalog-view/1"}, {"manifest", {{"snapshotId", "immutable-one"}}},
        {"records", Json::array({record("p-one", "p"), record("p-two", "p"), record("q-one", "q")})}};
    write(input, view.dump());
    CatalogResumePageOptions options; options.query.provider = "p"; options.query.limit = 1; options.query.include_package = true;
    options.state = cursor; options.destination = arena.dir / "first-page.json";
    const auto first = catalog_resume_page({input}, options);
    assert(first.at("pageWritten") == true && first.at("complete") == false);
    const auto page = Json::parse(read(options.destination));
    assert(page.at("format") == "cx-catalog-resume-page/1" && page.at("records")[0].at("id") == "p-one");
    assert(page.at("records")[0].at("package").at("name") == "p-one" && page.at("consumptionAllowed") == false);
    auto state = Json::parse(read(cursor));
    assert(state.at("cursor").at("providers").at("p").at("page") == 1);
    options.destination = arena.dir / "second-page.json";
    const auto second = catalog_resume_page({input}, options);
    assert(second.at("complete") == true && second.at("page").at("records")[0].at("id") == "p-two");
    options.destination = arena.dir / "nothing-more.json";
    const auto done = catalog_resume_page({input}, options);
    assert(done.at("complete") == true && done.at("pageWritten") == false && !fs::exists(options.destination));

    auto changed = options; changed.query.limit = 2;
    rejects([&] { catalog_resume_page({input}, changed); });
    view["manifest"]["snapshotId"] = "immutable-two"; write(input, view.dump());
    rejects([&] { catalog_resume_page({input}, options); });
    changed.reset = true; changed.destination = arena.dir / "reset-page.json";
    const auto restarted = catalog_resume_page({input}, changed);
    assert(restarted.at("page").at("records").size() == 2 && restarted.at("complete") == true);

    auto uncommitted = options; uncommitted.state = arena.dir / "uncommitted-cursor.json";
    uncommitted.destination = arena.dir / "occupied-page.json"; write(uncommitted.destination, "unrelated existing output");
    rejects([&] { catalog_resume_page({input}, uncommitted); });
    assert(!fs::exists(uncommitted.state) && read(uncommitted.destination) == "unrelated existing output");
    auto colliding = options; colliding.state = input;
    rejects([&] { catalog_resume_page({input}, colliding); });
    auto unknown = view; unknown["manifest"].erase("snapshotId"); const auto unknown_input = arena.dir / "unknown.json"; write(unknown_input, unknown.dump());
    auto explicitly_bound = options; explicitly_bound.state = arena.dir / "caller-cursor.json"; explicitly_bound.destination = arena.dir / "caller-page.json";
    rejects([&] { catalog_resume_page({unknown_input}, explicitly_bound); });
    explicitly_bound.snapshot = "caller-declared-immutable-input";
    assert(catalog_resume_page({unknown_input}, explicitly_bound).at("ok") == true);
    const auto flow = dispatch_catalog_flow("resume-page", {{"catalogs", Json::array({u8(input)})}, {"provider", "p"}, {"limit", 1},
        {"state", u8(arena.dir / "normal-cursor.json")}, {"destination", u8(arena.dir / "normal-page.json")}});
    assert(flow.at("pageWritten") == true && Json::parse(read(arena.dir / "normal-page.json")).at("records")[0].at("id") == "p-one");
}
