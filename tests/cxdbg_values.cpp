// SPDX-License-Identifier: Apache-2.0
#include "../src/cxdbg_values.hpp"

#include <cassert>
#include <limits>
#include <string>

using namespace cx::debug;

int main() {
    ValueTable table;
    table.replace({
        Value::aggregate("state", {
            Value::signed_integer("delta", -42),
            Value::array("items", {
                Value::aggregate("", {Value::boolean("ready", true)}),
                Value::aggregate("", {
                    Value::unsigned_integer("id", std::numeric_limits<std::uint64_t>::max()),
                    Value::optimized_out("cached", "removed by optimizer")
                })
            }),
            Value::unavailable("remote", "not supplied"),
            Value::floating("ratio", 1.5),
            Value::string("label", "a\n\"b")
        })
    });
    auto roots = table.roots();
    assert(roots.size() == 1 && roots[0].child_count == 5);
    const auto root_ref = roots[0].variables_reference;
    assert(root_ref != 0 && table.roots()[0].variables_reference == root_ref);
    auto fields = table.children(root_ref);
    assert(fields && fields->size() == 5);
    assert((*fields)[0].value == "-42");
    assert((*fields)[2].value == "<unavailable: not supplied>");
    assert((*fields)[3].value == "1.5");
    assert((*fields)[4].value == "\"a\\x0a\\\"b\"");
    const auto array_ref = (*fields)[1].variables_reference;
    auto page = table.children(array_ref, 1, 1);
    assert(page && page->size() == 1 && (*page)[0].name == "[1]");
    assert(table.children(array_ref, 99)->empty());
    std::string error;
    auto ready = table.evaluate("state.items[0].ready", error);
    assert(ready && ready->value == "true" && error.empty());
    auto id = table.evaluate("state.items[1].id", error);
    assert(id && id->value == "18446744073709551615");
    auto cached = table.evaluate("state.items[1].cached", error);
    assert(cached && cached->type == "optimized-out");
    assert(!table.evaluate("state.remote.field", error) && error == "not supplied");
    assert(!table.evaluate("state.items[2]", error) && !error.empty());
    assert(!table.evaluate("state.items[-1]", error));
    assert(!table.evaluate("state.items[999999999999999999999999999999]", error));
    assert(!table.evaluate("state.items[0].ready()", error));
    assert(!table.evaluate("state.delta + 1", error));
    assert(!table.evaluate("missing", error));
    assert(!table.evaluate("state.", error));
    table.replace({Value::boolean("new_value", false)});
    assert(!table.children(root_ref));
    assert(!table.children(array_ref));

    ValueLimits limits;
    limits.max_depth = 1;
    limits.max_children = 1;
    limits.max_text = 8;
    ValueTable limited(limits);
    limited.replace({Value::aggregate("root", {
        Value::array("list", {Value::string("", "long text")}),
        Value::boolean("other", false)
    })});
    auto limited_root = limited.roots().at(0);
    assert(limited_root.child_count == 1 && limited_root.children_truncated);
    auto limited_children = limited.children(limited_root.variables_reference);
    assert(limited_children && limited_children->size() == 1);
    assert((*limited_children)[0].variables_reference == 0);
    assert((*limited_children)[0].children_truncated);
    assert(!limited.evaluate("root.list[0]", error));
    auto text = limited.evaluate("root.list", error);
    assert(text && text->value.size() <= limits.max_text);
    limited.clear();
    assert(!limited.children(limited_root.variables_reference));
}
