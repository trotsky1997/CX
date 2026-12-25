// SPDX-License-Identifier: Apache-2.0
#include <cx/test/named_case_filter.hpp>

#include <cassert>
#include <string>
#include <vector>

namespace {

void named_case_filter_source_tests() {
    using namespace cx::test;
    Registry registry;
    int calls = 0;
    ParameterBody<int> body = [&calls](Context&, const int&) { ++calls; };
    std::vector<NamedCase<int>> first;
    first.emplace_back("beta", 2);
    first.emplace_back("alpha", 1);
    first.emplace_back("a:b", 3);
    const auto registration = add_named_cases<int>(registry, "SuiteA", "Example", std::move(first), body);
    assert(registration.ok() && registration.registered == 3);
    const bool ordinary = registry.add_function("SuiteA", "Ordinary", [&calls](Context&) { ++calls; });
    assert(ordinary);
    std::vector<NamedCase<int>> second;
    second.emplace_back("alpha", 4);
    const auto other = add_named_cases<int>(registry, "SuiteB", "Example", std::move(second), body);
    assert(other.ok() && other.registered == 1);

    const auto all = select_named_cases(registry);
    assert(all.cases.size() == 4 && all.selected.size() == 4);
    assert(all.cases[0].name == "beta" && all.cases[1].name == "alpha");
    assert(all.cases[2].name == "a:b" && all.cases[3].registry_index == 4);
    for (const auto& decision : all.cases) assert(decision.selected);

    const auto subset = select_named_cases(registry, {"Suite?", "a*"});
    assert(subset.selected.size() == 3);
    assert(!subset.cases[0].selected && subset.cases[1].selected);
    assert(subset.selected[0].id == all.selected[1].id);
    assert(subset.selected[1].id == all.selected[2].id);
    assert(subset.selected[2].id == all.selected[3].id);

    const auto one = select_named_cases(registry, {"SuiteA", "a?b"});
    assert(one.selected.size() == 1 && one.cases[2].selected);
    const auto none = select_named_cases(registry, {"Missing", "*"});
    assert(none.selected.empty() && none.cases.size() == 4);
    for (const auto& decision : none.cases) assert(!decision.selected);

    Filter filter;
    filter.add(FilterRule{FilterAction::exclude, FilterField::id, all.selected[1].id});
    const auto filtered = select_named_cases(registry, {"*", "alpha"}, &filter);
    assert(filtered.selected.size() == 1 && filtered.cases[3].selected);
    assert(!named_case_name("ordinary"));
    assert(!named_case_name("name:999999999999999999999999999999999:x"));
    assert(!named_case_name("name:2:x"));
    assert(calls == 0);
}

void byte_glob_and_owned_snapshot() {
    using namespace cx::test;
    int calls = 0;
    const std::string name = "\xc3\xa9";
    const auto snapshot = [&] {
        Registry registry;
        auto registration = add_named_cases<int>(registry, "Suite.[x]", "case",
            {NamedCase<int>(name, 1), NamedCase<int>("a", 2)},
            [&](Context&, const int&) {++calls;});
        assert(registration.ok() && registration.registered == 2);
        const auto one_byte = select_named_cases(registry, {"Suite.[x]", "?"});
        assert(one_byte.selected.size() == 1 && one_byte.cases[1].selected);
        assert(select_named_cases(registry, {"Suite.x", "*"}).selected.empty());
        auto two_bytes = select_named_cases(registry, {"Suite.[x]", "??"});
        assert(two_bytes.selected.size() == 1 && two_bytes.cases[0].selected);
        return two_bytes;
    }();
    assert(snapshot.cases.size() == 2 && snapshot.cases[0].name == name);
    assert(snapshot.cases[0].registry_index == 0 && !snapshot.cases[1].selected);
    assert(snapshot.selected[0].id == snapshot.cases[0].info.id);
    assert(snapshot.selected[0].suite == "Suite.[x]" && calls == 0);
}

} // namespace

int main() {
    named_case_filter_source_tests();
    byte_glob_and_owned_snapshot();
}
