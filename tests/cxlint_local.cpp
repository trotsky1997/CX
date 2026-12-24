#include "cxlint.hpp"

#include <cassert>
#include <string_view>
#include <vector>

namespace {

std::vector<cx::lint::Finding> run(std::string_view source) {
    const auto lexed = cx::lint::lex(source);
    assert(!lexed.error.has_value());
    std::vector<cx::lint::Finding> findings;
    cx::lint::local_rules(lexed.tokens, findings);
    return findings;
}

bool has_rule(const std::vector<cx::lint::Finding>& findings, std::string_view rule) {
    for (const auto& finding : findings) if (finding.rule == rule) return true;
    return false;
}

std::size_t count_rule(const std::vector<cx::lint::Finding>& findings, std::string_view rule) {
    std::size_t count = 0;
    for (const auto& finding : findings) if (finding.rule == rule) ++count;
    return count;
}

} // namespace

int main() {
    using namespace cx::lint;

    const auto positive = run(R"(
typedef unsigned long Count;
void f() {
    const int value = 1;
    auto result = std::move(value);
    bool ready = true;
    if (ready == false) {}
}
)");
    assert(has_rule(positive, "cx.modern.typedef-alias"));
    assert(has_rule(positive, "cx.modern.redundant-move-const"));
    assert(has_rule(positive, "cx.modern.literal-bool-comparison"));
    for (const auto& finding : positive) assert(!finding.edit.has_value());

    const auto negative = run(R"(
#define HIDDEN typedef int Hidden;
void f(bool parameter, int unknown) {
    typedef int* Pointer;
    typedef int Many, More;
    auto a = std::move(parameter);
    auto b = std::move(unknown);
    bool local = false;
    if (other == true) {}
    if (local) {}
}
)");
    assert(!has_rule(negative, "cx.modern.typedef-alias"));
    assert(!has_rule(negative, "cx.modern.redundant-move-const"));
    assert(!has_rule(negative, "cx.modern.literal-bool-comparison"));

    const auto scopes = run(R"(
void f() {
    const int item = 1;
    {
        int item = 2;
        auto x = std::move(item);
    }
    auto y = std::move(item);
    {
        bool flag = true;
        if (flag == true) {}
    }
    if (flag == true) {}
}
)");
    assert(count_rule(scopes, "cx.modern.redundant-move-const") == 1);
    assert(count_rule(scopes, "cx.modern.literal-bool-comparison") == 1);

    const auto unknown_declarations = run(R"(
void f() {
    const auto value = make_value();
    auto moved = std::move(value);
    bool flag = make_flag();
    if (flag == false) {}
    bool other = get_flag(1);
}
)");
    assert(!has_rule(unknown_declarations, "cx.modern.redundant-move-const"));
    assert(has_rule(unknown_declarations, "cx.modern.literal-bool-comparison"));

    const auto qualified = run(R"(void f() { bool ready = true; if (obj.ready == false) {} })");
    assert(!has_rule(qualified, "cx.modern.literal-bool-comparison"));

    const auto calls = run(R"(
void f() {
    const int value = 3;
    consume(std::move(value));
    consume(std::move(other));
    std::move(value, other);
}
)");
    assert(count_rule(calls, "cx.modern.redundant-move-const") == 1);
}
