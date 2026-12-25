// SPDX-License-Identifier: Apache-2.0
#include "migration_test_inventory.hpp"
#include <cassert>
using cx::Json;
int main() {
    const Json tests = {{"math", {{"name", "edge.alpha"}}},
                        {"parser/first", {{"name", "first"}}},
                        {"parser/second", {{"name", "second"}}}};
    const Json report = {{"passed", 3}, {"cases", {{"math/edge.alpha", {{"status", 0}}},
                                                   {"parser/first", {{"status", 0}}},
                                                   {"parser/second", {{"status", 0}}}}}};
    const auto labels = cx::migration::verified_test_inventory(tests, report);
    assert((labels == std::set<std::string>{"edge.alpha", "first", "second"}));
    auto rejects = [&](const Json &contract, const Json &observed, const char *message) {
        bool rejected = false;
        try { (void)cx::migration::verified_test_inventory(contract, observed); }
        catch (const cx::internal::Failure &error) {
            assert(error.code == "migration");
            assert(std::string(error.what()) == message);
            rejected = true;
        }
        assert(rejected);
    };
    auto wrong = report;
    wrong["cases"].erase("math/edge.alpha");
    wrong["cases"]["unrelated/edge.alpha"] = {{"status", 0}};
    rejects(tests, wrong, "different test inventory");
    wrong = report; wrong["cases"]["parser/second"]["status"] = 1;
    rejects(tests, wrong, "failed test parser/second");
    wrong = report; wrong["cases"]["parser/second"]["status"] = false;
    rejects(tests, wrong, "failed test parser/second");
    wrong = report; wrong["passed"] = 2;
    rejects(tests, wrong, "different test inventory");
    wrong = report; wrong["cases"].erase("parser/second");
    rejects(tests, wrong, "different test inventory");
    wrong = report; wrong["passed"] = "3";
    rejects(tests, wrong, "invalid test inventory report");
    auto malformed = tests; malformed["parser/wrong"] = {{"name", "first"}};
    rejects(malformed, report, "invalid or duplicate test contract");
    malformed = tests; malformed["math/edge.alpha"] = {{"name", "edge.alpha"}};
    rejects(malformed, report, "invalid or duplicate test contract");
    const Json duplicate_labels = {{"a", {{"name", "same"}}}, {"b", {{"name", "same"}}}};
    const Json distinct = {{"passed", 2}, {"cases", {{"a/same", {{"status", 0}}}, {"b/same", {{"status", 0}}}}}};
    assert((cx::migration::verified_test_inventory(duplicate_labels, distinct) ==
            std::set<std::string>{"same"}));
}
