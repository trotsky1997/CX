// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_suggestions.hpp"

#include <cassert>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

using namespace cx::upstream_native;

int main() {
    const std::vector<CatalogSuggestionRecord> records{
        {"alpha", "main", "org.Editor", "Editor"},
        {"beta", "main", "org.Editor", "Editor"},
        {"alpha", "other", "org.Editor", "Editor"},
        {"alpha", "main", "org.Editor", "Editor"},
        {"alpha", "main", "org.Viewer", "Image Viewer"},
        {"alpha", "main", "org.EditPlus", "Edit Plus"},
        {"alpha", "main", "org.editor", "Lowercase ID"}
    };
    CatalogSuggestions index(records);
    assert(index.size() == 6);
    assert(index.search("", 0).empty());
    assert(index.complete("missing", 10).empty());
    const auto editors = index.search("eDiToR", 20);
    assert(editors.size() == 4);
    assert(editors[0].record.provider == "alpha");
    assert(editors[0].record.registry == "main");
    assert(editors[1].record.registry == "other");
    assert(editors[2].record.provider == "beta");
    assert(editors[0].label != editors[1].label);
    assert(editors[0].label != editors[2].label);
    const auto prefix = index.complete("ORG.EDIT", 20);
    assert(prefix.size() == 5);
    assert(index.complete("viewer", 20).empty());
    const auto substring = index.search("viewer", 20);
    assert(substring.size() == 1);
    assert(substring[0].record.native_id == "org.Viewer");
    const auto limited = index.search("", 2);
    assert(limited.size() == 2);
    const auto all = index.search("", std::numeric_limits<std::size_t>::max());
    assert(all.size() == index.size());

    auto reversed = records;
    std::reverse(reversed.begin(), reversed.end());
    CatalogSuggestions reordered(reversed);
    const auto again = reordered.search("", 20);
    for (std::size_t i = 0; i < all.size(); ++i)
        assert(all[i].label == again[i].label);

    Json rows = Json::array();
    for (const auto& r : records) {
        rows.push_back({{"provider", r.provider}, {"registry", r.registry},
                        {"native_id", r.native_id}, {"name", r.name}});
    }
    const auto imported = CatalogSuggestions::from_records(rows);
    assert(imported.size() == index.size());
    assert(imported.complete("EDITOR", 2).size() == 2);
    bool rejected = false;
    try {
        rows.push_back(Json::object());
        (void)CatalogSuggestions::from_records(rows);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    assert(rejected);

    std::vector<CatalogSuggestionRecord> many;
    for (std::size_t i = 0; i < catalog_suggestions_max_limit + 5; ++i)
        many.push_back({"provider", "registry", std::to_string(i), "Package"});
    CatalogSuggestions bounded(many);
    assert(bounded.complete("pack", std::numeric_limits<std::size_t>::max()).size() ==
           catalog_suggestions_max_limit);
    return 0;
}
