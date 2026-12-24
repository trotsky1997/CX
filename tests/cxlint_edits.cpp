#include "cxlint.hpp"

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

using cx::lint::Edit;
using cx::lint::apply_edits;

namespace {
void expect(bool condition, const char* message) {
    if (!condition) { std::cerr << message << '\n'; std::exit(1); }
}
void rejected(std::string_view source, const std::vector<Edit>& edits) {
    std::string error;
    expect(!apply_edits(source, edits, error).has_value() && !error.empty(), "expected rejection");
}
}

int main() {
    std::string error = "stale";
    std::vector<Edit> unsorted{{3, 1, "X"}, {0, 1, "A"}, {1, 2, "B"}};
    auto result = apply_edits("abcd", unsorted, error);
    expect(result && *result == "ABX" && error.empty(), "unsorted adjacent edits");

    std::vector<Edit> duplicates{{1, 1, "x"}, {1, 1, "x"}};
    result = apply_edits("abc", duplicates, error);
    expect(result && *result == "axc", "identical edits coalesce");

    std::vector<Edit> inserts{{0, 0, "<"}, {3, 0, ">"}};
    result = apply_edits("abc", inserts, error);
    expect(result && *result == "<abc>", "boundary and EOF insertions");
    const std::vector<Edit> tail{{1, 2, ""}, {3, 0, "\n"}};
    result = apply_edits("a  ", tail, error);
    expect(result && *result == "a\n", "remove trailing whitespace and insert final newline");
    result = apply_edits("", {}, error);
    expect(result && result->empty(), "empty source");

    rejected("abcd", {{0, 3, "x"}, {2, 1, "y"}});
    rejected("ab", {{0, 3, "x"}});
    rejected("ab", {{1, 0, "x"}, {1, 0, "y"}});
    rejected("\xC3\xA9", {{1, 1, "x"}});
    const std::vector<Edit> utf8_replacement{{0, 2, "ok"}};
    result = apply_edits("\xC3\xA9", utf8_replacement, error);
    expect(result && *result == "ok", "UTF-8 scalar replacement");
}
