// SPDX-License-Identifier: Apache-2.0
#include "migration_json.hpp"
#include <cassert>
using namespace cx::migration;
int main() {
    const JsonBounds object1{JsonRoot::object, 3, 1, 30};
    const JsonBounds object2{JsonRoot::object, 3, 2, 30};
    const JsonBounds array1{JsonRoot::array, 3, 1, 30};
    const JsonBounds array2{JsonRoot::array, 3, 2, 30};
    assert(parse_migration_json("{}", object1).is_object());
    assert(parse_migration_json("[]", array1).is_array());
    assert(parse_migration_json("{\"x\":{},\"y\":[]}", object2).size() == 2);
    assert(parse_migration_json("[{},[]]", array2).size() == 2);
    assert(parse_migration_json("{\"x\":{\"y\":3}}", object2).at("x").at("y") == 3);
    assert(parse_migration_json("true", {JsonRoot::scalar, 0, 0, 1}) == true);

    auto reject = [](const std::string &text, JsonBounds bound, JsonIssue issue) {
        bool failed = false;
        try { (void)parse_migration_json(text, bound); }
        catch (JsonIssue e) { assert(e == issue); failed = true; }
        assert(failed);
    };
    reject("{}", {JsonRoot::object, 0, 0, 30}, JsonIssue::limit);
    reject("[]", {JsonRoot::array, 0, 0, 30}, JsonIssue::limit);
    reject("{\"x\":{}}", object1, JsonIssue::limit);
    reject("{\"x\":[]}", object1, JsonIssue::limit);
    reject("[{}]", array1, JsonIssue::limit);
    reject("[[]]", array1, JsonIssue::limit);
    reject("{\"x\":{\"y\":[]}}", object2, JsonIssue::limit);
    reject("[[{}]]", array2, JsonIssue::limit);
    reject("[]", object1, JsonIssue::root);
    reject("{\"x\":1,\"x\":2}", object1, JsonIssue::duplicate);
    reject("{\"x\":", object1, JsonIssue::malformed);
    reject("{\"x\":1,\"y\":2}", {JsonRoot::object, 1, 1, 30}, JsonIssue::root);
    reject("[1]", {JsonRoot::array, 3, 1, 1}, JsonIssue::limit);
}
