#include "../src/cxlint_noexcept_facts.hpp"

#include <array>
#include <limits>
#include <string_view>

namespace {

using namespace cx::lint;

bool test_proven_escape() {
    constexpr std::string_view source = "void f() noexcept { throw 1; }";
    constexpr auto offset = source.find("throw 1");
    const std::array facts{
        NoexceptThrowFact{{offset, 7}, NoexceptBoundaryState::nonthrowing,
                          ThrowEscapeState::escapes_boundary}
    };
    const auto findings = noexcept_rule_findings(source, facts);
    if (findings.size() != 1) return false;
    const auto& finding = findings.front();
    return finding.rule == "CXLINT-NOEXCEPT-THROW" &&
           finding.severity == Severity::warning &&
           finding.offset == offset && finding.length == 7 &&
           source.substr(finding.offset, finding.length) == "throw 1" &&
           !finding.edit.has_value();
}

bool test_unproven_and_contained() {
    constexpr std::string_view source = "void f() noexcept { throw 1; }";
    constexpr SourceRange range{source.find("throw 1"), 7};
    const std::array facts{
        NoexceptThrowFact{range, NoexceptBoundaryState::unknown,
                          ThrowEscapeState::escapes_boundary},
        NoexceptThrowFact{range, NoexceptBoundaryState::potentially_throwing,
                          ThrowEscapeState::escapes_boundary},
        NoexceptThrowFact{range, NoexceptBoundaryState::nonthrowing,
                          ThrowEscapeState::unknown},
        NoexceptThrowFact{range, NoexceptBoundaryState::nonthrowing,
                          ThrowEscapeState::contained},
        NoexceptThrowFact{}
    };
    return noexcept_rule_findings(source, facts).empty();
}

bool test_ranges() {
    constexpr std::string_view source = "abc";
    constexpr auto max = std::numeric_limits<std::size_t>::max();
    const std::array facts{
        NoexceptThrowFact{{0, 0}, NoexceptBoundaryState::nonthrowing, ThrowEscapeState::escapes_boundary},
        NoexceptThrowFact{{3, 1}, NoexceptBoundaryState::nonthrowing, ThrowEscapeState::escapes_boundary},
        NoexceptThrowFact{{4, 1}, NoexceptBoundaryState::nonthrowing, ThrowEscapeState::escapes_boundary},
        NoexceptThrowFact{{1, max}, NoexceptBoundaryState::nonthrowing, ThrowEscapeState::escapes_boundary},
        NoexceptThrowFact{{max, 2}, NoexceptBoundaryState::nonthrowing, ThrowEscapeState::escapes_boundary},
        NoexceptThrowFact{{2, 1}, NoexceptBoundaryState::nonthrowing, ThrowEscapeState::escapes_boundary}
    };
    const auto findings = noexcept_rule_findings(source, facts);
    return findings.size() == 1 && findings.front().offset == 2 &&
           findings.front().length == 1;
}

bool test_semantics_only() {
    constexpr std::string_view source = "void f() noexcept { throw 1; }";
    const std::array unknown{NoexceptThrowFact{{source.find("throw 1"), 7}}};
    const std::array proven{
        NoexceptThrowFact{{0, 1}, NoexceptBoundaryState::nonthrowing,
                          ThrowEscapeState::escapes_boundary}
    };
    return noexcept_rule_findings(source, unknown).empty() &&
           noexcept_rule_findings(source, proven).size() == 1 &&
           noexcept_rule_findings(source, {}).empty() &&
           noexcept_rule_findings({}, proven).empty();
}

} // namespace

int main() {
    if (!test_proven_escape()) return 1;
    if (!test_unproven_and_contained()) return 2;
    if (!test_ranges()) return 3;
    if (!test_semantics_only()) return 4;
    return 0;
}
