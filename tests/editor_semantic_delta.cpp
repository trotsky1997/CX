// SPDX-License-Identifier: Apache-2.0
#include "../src/editor_semantic_delta.hpp"
#include <cassert>
#include <cstdint>
#include <stdexcept>

using namespace cx;
using namespace cx::editor;

namespace {
Json tokens(std::initializer_list<std::uint32_t> values) {
    Json out = Json::array();
    for (auto value : values) out.push_back(value);
    return out;
}

Json apply_delta(Json data, const Json& response) {
    if (response.contains("data")) return response.at("data");
    assert(response.contains("edits"));
    assert(response.at("edits").is_array());
    assert(response.at("edits").size() <= 1);
    for (const auto& edit : response.at("edits")) {
        const auto start = edit.at("start").get<std::size_t>();
        const auto count = edit.at("deleteCount").get<std::size_t>();
        assert(start <= data.size() && count <= data.size() - start);
        assert(start % 5 == 0 && count % 5 == 0);
        Json next = Json::array();
        for (std::size_t i = 0; i < start; ++i) next.push_back(data[i]);
        if (edit.contains("data")) {
            assert(edit.at("data").size() % 5 == 0);
            for (const auto& value : edit.at("data")) next.push_back(value);
        }
        for (std::size_t i = start + count; i < data.size(); ++i) next.push_back(data[i]);
        data = std::move(next);
    }
    return data;
}

void expect_invalid(SemanticDeltaCache& cache, const Json& data) {
    bool caught = false;
    try { (void)cache.full("file:///a.cpp", 1, 1, data); }
    catch (const std::invalid_argument&) { caught = true; }
    assert(caught);
}

void test_updates() {
    SemanticDeltaCache cache;
    const string uri = "file:///a.cpp";
    const auto a = tokens({0, 1, 2, 3, 0, 0, 4, 2, 4, 0, 1, 0, 3, 5, 1});
    const auto b = tokens({0, 1, 2, 3, 0, 0, 4, 3, 4, 0, 1, 0, 3, 5, 1});
    const auto first = cache.full(uri, 1, 10, a);
    assert(first.at("data") == a && !first.contains("edits"));
    const auto id = first.at("resultId").get<string>();
    assert(cache.full(uri, 1, 10, a).at("resultId") == id);
    assert(cache.size() == 1);

    const auto unchanged = cache.delta(uri, 1, 10, id, a);
    assert(unchanged.at("resultId") == id);
    assert(unchanged.at("edits").empty());
    assert(!unchanged.contains("data"));

    const auto changed = cache.delta(uri, 2, 11, id, b);
    assert(changed.at("resultId") != id);
    assert(changed.at("edits").size() == 1);
    const auto& edit = changed.at("edits")[0];
    assert(edit.at("start") == 5 && edit.at("deleteCount") == 5);
    assert(edit.at("data") == tokens({0, 4, 3, 4, 0}));
    assert(apply_delta(a, changed) == b);

    const auto metadata = cache.delta(uri, 2, 12, changed.at("resultId").get<string>(), b);
    assert(metadata.at("edits").empty());
    assert(metadata.at("resultId") != changed.at("resultId"));
    const auto other_uri = cache.delta("file:///b.cpp", 1, 10, id, a);
    assert(other_uri.contains("data") && !other_uri.contains("edits"));
    assert(other_uri.at("resultId") != id);
    const auto unknown = cache.delta(uri, 3, 13, "unknown", b);
    assert(unknown.contains("data") && unknown.at("data") == b);
}

void test_insert_delete() {
    SemanticDeltaCache cache;
    const string uri = "file:///a.cpp";
    const auto empty = Json::array();
    const auto a = tokens({0, 1, 2, 3, 0});
    const auto b = tokens({0, 1, 2, 3, 0, 0, 4, 2, 4, 0});
    const auto first = cache.full(uri, 0, 0, empty);
    const auto added = cache.delta(uri, 1, 1, first.at("resultId").get<string>(), a);
    assert(added.at("edits")[0].at("start") == 0);
    assert(added.at("edits")[0].at("deleteCount") == 0);
    assert(apply_delta(empty, added) == a);
    const auto appended = cache.delta(uri, 2, 2, added.at("resultId").get<string>(), b);
    assert(appended.at("edits")[0].at("start") == 5);
    assert(apply_delta(a, appended) == b);
    const auto removed = cache.delta(uri, 3, 3, appended.at("resultId").get<string>(), a);
    assert(removed.at("edits")[0].at("start") == 5);
    assert(removed.at("edits")[0].at("deleteCount") == 5);
    assert(!removed.at("edits")[0].contains("data"));
    assert(apply_delta(b, removed) == a);
    const auto cleared = cache.delta(uri, 4, 4, removed.at("resultId").get<string>(), empty);
    assert(cleared.at("edits")[0].at("deleteCount") == 5);
    assert(apply_delta(a, cleared) == empty);
}

void test_bounds() {
    const auto a = tokens({0, 1, 2, 3, 0});
    const auto b = tokens({0, 2, 2, 3, 0});
    const auto large = tokens({0, 1, 2, 3, 0, 0, 4, 2, 4, 0});
    SemanticDeltaCache cache({1, 5, 5});
    const auto first = cache.full("a", 1, 1, a);
    const auto id = first.at("resultId").get<string>();
    const auto next = cache.delta("a", 2, 2, id, b);
    assert(next.contains("edits") && apply_delta(a, next) == b);
    assert(cache.size() == 1 && cache.cached_integers() == 5);
    assert(cache.delta("a", 3, 3, id, a).contains("data"));
    const auto oversized = cache.delta("a", 4, 4, "missing", large);
    assert(oversized.at("data") == large && !oversized.contains("resultId"));
    assert(cache.size() == 1 && cache.cached_integers() == 5);
    cache.erase("other");
    assert(cache.size() == 1);
    cache.erase("a");
    assert(cache.size() == 0 && cache.cached_integers() == 0);
    const auto before_clear = cache.full("a", 1, 1, a).at("resultId");
    cache.clear();
    assert(cache.full("a", 1, 1, a).at("resultId") != before_clear);

    SemanticDeltaCache total_limited({4, 10, 5});
    total_limited.full("a", 1, 1, a);
    total_limited.full("b", 1, 1, b);
    assert(total_limited.size() == 1 && total_limited.cached_integers() == 5);
    const auto no_store = total_limited.full("c", 1, 1, large);
    assert(!no_store.contains("resultId") && no_store.at("data") == large);
    SemanticDeltaCache disabled({0, 10, 10});
    assert(!disabled.full("a", 1, 1, a).contains("resultId"));
    assert(disabled.size() == 0);
    SemanticDeltaCache empty_only({2, 0, 0});
    assert(empty_only.full("a", 1, 1, Json::array()).contains("resultId"));
    assert(!empty_only.full("a", 2, 2, a).contains("resultId"));
}

void test_invalid() {
    SemanticDeltaCache cache;
    expect_invalid(cache, nullptr);
    expect_invalid(cache, Json::array({1, 2}));
    expect_invalid(cache, Json::array({0, 1, 0, 2, 0}));
    expect_invalid(cache, Json::array({0, -1, 2, 2, 0}));
    expect_invalid(cache, Json::array({0, 1.5, 2, 2, 0}));
    expect_invalid(cache, Json::array({0, true, 2, 2, 0}));
    expect_invalid(cache, Json::array({0, 2147483648ULL, 2, 2, 0}));
    assert(cache.size() == 0);
}
}

int main() {
    test_updates();
    test_insert_delete();
    test_bounds();
    test_invalid();
}
