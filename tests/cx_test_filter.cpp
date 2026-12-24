// SPDX-License-Identifier: Apache-2.0
#include <cx/test/filter.hpp>

#include <cassert>
#include <string>
#include <vector>

int main() {
    using namespace cx::test;
    const std::vector<TestInfo> tests{
        {"math", "adds", "math.adds", "math.cpp", {"fast", "unit"}},
        {"math", "divides", "math.divides", "math.cpp", {"slow", "unit"}},
        {"io", "reads", "io.reads", "io.cpp", {"fast"}},
    };

    Filter literal;
    literal.add({FilterAction::include, FilterField::tag, "fast"});
    literal.add({FilterAction::exclude, FilterField::name, "reads"});
    assert(literal.matches(tests[0]));
    assert(!literal.matches(tests[1]));
    assert(!literal.matches(tests[2]));
    assert(literal.select(tests).size() == 1);

    Filter regex_any;
    regex_any.add(RegexRule{FilterAction::include, RegexScope::any, "^math\\.", true, true});
    assert(regex_any.matches(tests[0]));
    assert(!regex_any.matches(tests[2]));

    Filter regex_all;
    regex_all.add(RegexRule{FilterAction::include, RegexScope::all, "math", true, true});
    assert(!regex_all.matches(tests[0]));

    Filter invalid;
    invalid.add(RegexRule{FilterAction::include, RegexScope::any, "[", true, false});
    assert(!invalid.diagnostics().empty());
    assert(!invalid.matches(tests[0]));

    Filter owned;
    {
        std::string pattern = "adds";
        owned.add(RegexRule{FilterAction::include, RegexScope::any, pattern, true, false});
        pattern.assign("changed");
    }
    assert(owned.matches(tests[0]));
    assert(!owned.matches(tests[1]));

    Filter empty;
    assert(empty.matches(tests[0]));
}
