// SPDX-License-Identifier: Apache-2.0
#include <cx/test/table.hpp>
#include <cassert>
#include <set>
#include <string>
#include <vector>

int main() {
    using namespace cx::test;
    using cx::model::impl::value;
    Registry registry;
    std::set<int> executed;
    {
        std::vector<NamedTableRow> rows{
            {"café", value(1)}, {"a:b*", value(2)}, {"bad\nname", value(3)},
            {std::string("zero\0name", 9), value(4)},
            {std::string("del") + char(0x7f), value(5)},
            {std::string("utf") + char(0xff), value(6)}
        };
        ParameterBody<int> body = [&](Context&, const int& input) { executed.insert(input); };
        const auto registered = add_table<int>(registry, "table", "case", std::span<const NamedTableRow>(rows), body);
        assert(!registered.ok() && registered.registered == 2 && registered.issues.size() == 4);
        for (std::size_t i = 0; i < registered.issues.size(); ++i) {
            assert(registered.issues[i].kind == TableIssueKind::invalid_name);
            assert(registered.issues[i].index == i + 2);
        }
    }
    assert(registry.list().size() == 2 && executed.empty());
    auto result = Runner{}.run(registry);
    assert(result.ok() && result.passed == 2);
    assert((executed == std::set<int>{1, 2}));
}
