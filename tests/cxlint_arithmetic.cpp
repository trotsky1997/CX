#include "cxlint.hpp"

#include <cassert>
#include <string_view>
#include <vector>

namespace {

std::vector<cx::lint::Finding> findings_for(std::string_view source) {
    const auto lexed = cx::lint::lex(source);
    assert(!lexed.error);
    std::vector<cx::lint::Finding> findings;
    cx::lint::arithmetic_rules(lexed.tokens, findings);
    return findings;
}

bool has_rule(const std::vector<cx::lint::Finding>& findings, std::string_view id) {
    for (const auto& finding : findings) {
        if (finding.rule == id) {
            return true;
        }
    }
    return false;
}

void test_integer_division() {
    const auto findings = findings_for("double ratio = 5 / 2;");
    assert(findings.size() == 1);
    assert(has_rule(findings, "cx.numeric.integer-division"));
    assert(!findings.front().edit);
}

void test_literal_divide_by_zero() {
    const auto findings = findings_for("int quotient = 12 / 00;");
    assert(findings.size() == 1);
    assert(has_rule(findings, "cx.numeric.literal-divide-by-zero"));
    assert(!findings.front().edit);
}

void test_literal_remainder_by_zero() {
    for (const std::string_view source : {"int remainder = 12 % 0;",
                                          "int remainder = 12 % 00;"}) {
        const auto findings = findings_for(source);
        assert(findings.size() == 1);
        const auto& finding = findings.front();
        assert(finding.rule == "cx.numeric.literal-remainder-by-zero");
        assert(finding.severity == cx::lint::Severity::warning);
        assert(!finding.edit);
        assert(source.substr(finding.offset, finding.length) ==
               source.substr(source.find('%'), source.find(';') - source.find('%')));
    }
}

void test_remainder_non_matches() {
    assert(findings_for("int remainder = 12 % 10;").empty());
    assert(findings_for("int remainder = value % 0;").empty());
    assert(findings_for("int remainder = 12 % other;").empty());
    assert(findings_for("int remainder = 12 % 0 + 1;").empty());
    assert(findings_for("int remainder = sizeof(12 % 0);").empty());
    assert(findings_for("// int remainder = 12 % 0;\nint ok = 4 % 2;").empty());
    assert(findings_for("const char* text = \"int remainder = 12 % 0;\";").empty());
}

void test_return_zero_denominator() {
    for (const std::string_view source : {"return 7 / 0;", "return 7 % 0;",
            "return /* a */ 7 /* b */ / /* c */ 00 /* d */;",
            "if (ready) return /* a */ 7 /* b */ % /* c */ 00 /* d */;"}) {
        const auto findings = findings_for(source);
        assert(findings.size() == 1);
        const auto& finding = findings.front();
        const auto slash = source.find(" / ", source.find('7'));
        const auto percent = source.find(" % ", source.find('7'));
        const auto op = slash != std::string_view::npos &&
                (percent == std::string_view::npos || slash < percent)
            ? slash + 1 : percent + 1;
        const auto end = source.find('0', op) + 1;
        const auto divisor_end = source[end] == '0' ? end + 1 : end;
        assert(finding.rule == (source[op] == '/' ? "cx.numeric.literal-divide-by-zero"
                                                  : "cx.numeric.literal-remainder-by-zero"));
        assert(finding.severity == cx::lint::Severity::warning);
        assert(!finding.edit);
        assert(finding.offset == op);
        assert(finding.length == divisor_end - op);
    }
}

void test_return_non_matches() {
    for (const std::string_view source : {
            "return 7 / 2;", "return 7 % 2;", "return value / 0;", "return value % 0;",
            "return 7 / other;", "return 7 % other;", "return 7 / 0 + 1;",
            "return 7 % 0 + 1;", "return 1 + 7 / 0;", "return 1 + 7 % 0;",
            "return (7 / 0);", "return (7 % 0);", "return sizeof(7 / 0);",
            "return sizeof(7 % 0);", "return 7 / 0.0;", "return 7 % 0x0;",
            "#define EXAMPLE return 7 / 0;\n", "#define EXAMPLE return 7 % 0;\n",
            "// return 7 / 0;\n", "// return 7 % 0;\n",
            "const char* text = \"return 7 / 0;\";",
            "const char* text = \"return 7 % 0;\";"}) {
        assert(findings_for(source).empty());
    }
}

void test_non_matches() {
    assert(findings_for("double ratio = 5.0 / 2;").empty());
    assert(findings_for("double ratio = 8 / 2;").empty());
    assert(findings_for("std::double ratio = 5 / 2;").empty());
    assert(findings_for("DOUBLE ratio = 5 / 2;").empty());
    assert(findings_for("#define ratio 5 / 2\ndouble ratio = 5 / 2;").size() == 1);
    assert(findings_for("// double ratio = 5 / 2;\nint ok = 4 / 2;").empty());
    assert(findings_for("const char* text = \"double ratio = 5 / 2;\";").empty());
    assert(findings_for("int value = sizeof(5 / 0);").empty());
    assert(findings_for("int value = 5 / 0 + 1;").empty());
    assert(findings_for("int value = 5 / other;").empty());
}

} // namespace

int main() {
    test_integer_division();
    test_literal_divide_by_zero();
    test_literal_remainder_by_zero();
    test_remainder_non_matches();
    test_return_zero_denominator();
    test_return_non_matches();
    test_non_matches();
}
