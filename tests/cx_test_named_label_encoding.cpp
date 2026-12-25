// SPDX-License-Identifier: Apache-2.0
#include <cx/test/named_case_filter.hpp>
#include <cassert>
using namespace cx::test;

int main() {
    assert(!named_case_name("ordinary name:1:x"));
    assert(!named_case_name("ordinary/case:7:name:1:x"));
    assert(!named_case_name("ordinary/case:08:name:1:x"));
    assert(!named_case_name("ordinary/case:9:name:01:x"));
    assert(!named_case_name("ordinary/case:999999999999999999999999999:name:1:x"));
    assert(!named_case_name("ordinary/case:8:name:1:\n"));
    assert(named_case_name("ordinary/case:8:name:1:x") == "x");

    Registry registry;
    int called = 0;
    assert(registry.add_function("Suite", "plain name:1:x", [&](Context&) { ++called; }));
    auto body = [&](Context&, const int&) { ++called; };
    auto named = add_named_cases<int>(registry, "Suite", "base/case:8:name:1:x",
        {NamedCase<int>("name:1:x", 7), NamedCase<int>("a/case:8:name:1:x", 9)}, body);
    assert(named.ok() && named.registered == 2);
    auto selection = select_named_cases(registry);
    assert(selection.cases.size() == 2);
    assert(selection.cases[0].registry_index == 1 && selection.cases[0].name == "name:1:x");
    assert(selection.cases[1].registry_index == 2 && selection.cases[1].name == "a/case:8:name:1:x");
    assert(select_named_cases(registry, {"Suite", "x"}).selected.empty());
    assert(called == 0);
}
