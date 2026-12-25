// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    Location declaration{"CMakeLists.txt", 5, 2};
    Location first{"CMakeLists.txt", 11, 4};
    Location second{"CMakeLists.txt", 13, 4};
    Target target;
    target.name = "probe";
    target.kind = "app";
    target.output = "probe";
    target.origin = declaration;
    target.units.push_back({"probe.cpp", declaration, {}, false});
    Test a{"first", {"--one"}, 0, {"fast"}, first};
    Test b{"second", {}, 1, {}, second};

    target.tests = {a};
    auto single = target.config().at("native");
    assert(single.at("kind") == "test" && single.at("label") == "first");
    assert(!single.contains("timeout") && single.at("arguments").at(0) == "--one");
    a.timeout = 86400;
    target.tests = {a};
    assert(target.config().at("native").at("timeout") == 86400);
    target.tests = {a, b};
    auto tests = target.config().at("native").at("tests");
    assert(tests[0].at("timeout") == 86400 && tests[1].at("timeout") == 1);
    assert(tests[0].at("tags").at(0) == "fast");
    assert(tests[0].at("label") == "first" && tests[1].at("label") == "second");
    assert(target.data().at("tests")[1].at("name") == "second");
    b.label = "First"; // identity remains case-sensitive.
    target.tests = {a,b};
    assert(target.config().at("native").at("tests")[1].at("label") == "First");

    auto rejects = [&](std::vector<Test> cases, int line, const char* msg, bool report) {
        target.tests = std::move(cases);
        bool rejected = false;
        try {
            if (report) (void)target.data();
            else (void)target.config();
        }
        catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-test");
            const auto& diag = e.evidence.at("diagnostics").at(0);
            assert(diag.at("file") == "CMakeLists.txt" && diag.at("line") == line &&
                   diag.at("column") == 4 && diag.at("message") == msg);
            rejected = true;
        }
        assert(rejected);
    };
    b.label = "first";
    rejects({a,b}, 13, "duplicate test name first", false);
    rejects({a,b}, 13, "duplicate test name first", true);
    b.label.clear();
    rejects({b}, 13, "test name must not be empty", false);
    b.label = "second";
    b.timeout = -1;
    constexpr auto timeout = "test timeout must be 1 to 86400 seconds, or zero when unspecified";
    rejects({b}, 13, timeout, false);
    b.timeout = 86401;
    rejects({a,b}, 13, timeout, true);
}
