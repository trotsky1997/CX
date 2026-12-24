// SPDX-License-Identifier: Apache-2.0
#include "../src/editor_prepare_rename.hpp"
#include <cassert>
#include <vector>

using namespace cx::editor;

namespace {
Json point(int line, int character) {
    return {{"line", line}, {"character", character}};
}
Json span(int line, int begin, int end) {
    return {{"start", point(line, begin)}, {"end", point(line, end)}};
}
}

int main() {
    const string uri = "file:///test.cpp";
    const string text = "int alpha;\nalpha beta;\n";
    const SymbolIdentity alpha{"cxc", "alpha-id"};
    const SymbolIdentity beta{"cxc", "beta-id"};
    std::vector<SymbolOccurrence> facts{
        {alpha, uri, span(0, 4, 9), 7},
        {alpha, uri, span(1, 0, 5), 7},
        {beta, uri, span(1, 6, 10), 7}
    };
    const auto declaration = prepare_rename_at(uri, text, 7, point(0, 5), facts);
    assert(declaration.at("range") == span(0, 4, 9));
    assert(declaration.at("placeholder") == "alpha");
    const auto reference = prepare_rename_at(uri, text, 7, point(1, 0), facts);
    assert(reference.at("range") == span(1, 0, 5));
    assert(reference.at("placeholder") == "alpha");
    assert(prepare_rename_at(uri, text, 7, point(1, 5), facts).is_null());
    assert(prepare_rename_at(uri, text, 8, point(0, 5), facts).is_null());
    assert(prepare_rename_at(uri, text, 7, point(0, 0), facts).is_null());
    assert(prepare_rename_at("file:///other.cpp", text, 7, point(0, 5), facts).is_null());
    assert(prepare_rename_at(uri, text, 7, point(1, 7), {}).is_null());

    facts.push_back(facts.front());
    assert(prepare_rename_at(uri, text, 7, point(0, 5), facts) == declaration);
    facts.push_back({{"other-provider", "alpha-id"}, uri, span(0, 4, 9), 7});
    assert(prepare_rename_at(uri, text, 7, point(0, 5), facts).is_null());
    facts.pop_back();
    facts.push_back({alpha, uri, span(0, 4, 7), 7});
    assert(prepare_rename_at(uri, text, 7, point(0, 5), facts).is_null());
    facts.pop_back();
    facts.push_back({{"", "alpha-id"}, uri, span(0, 4, 9), 7});
    assert(prepare_rename_at(uri, text, 7, point(0, 5), facts).is_null());

    const string unicode = "\xf0\x9f\x98\x80 alpha";
    const std::vector<SymbolOccurrence> unicode_facts{
        {alpha, uri, span(0, 3, 8), 7}
    };
    const auto unicode_result = prepare_rename_at(uri, unicode, 7, point(0, 4), unicode_facts);
    assert(unicode_result.at("range") == span(0, 3, 8));
    assert(unicode_result.at("placeholder") == "alpha");

    const std::vector<SymbolOccurrence> unsupported{
        {alpha, uri, span(0, 0, 3), 7}
    };
    assert(prepare_rename_at(uri, "a+b", 7, point(0, 1), unsupported).is_null());
    assert(prepare_rename_at(uri, "int", 7, point(0, 1), unsupported).is_null());
    return 0;
}
