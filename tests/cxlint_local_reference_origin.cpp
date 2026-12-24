#include "../src/cxlint_local_reference_origin.hpp"

#include <cassert>
#include <string_view>
#include <vector>

using namespace cx::lint;

int main() {
    constexpr std::string_view source = "return local_view; return caller_view;";
    const LocalReferenceOriginFact local{
        SourceRange{7, 5}, SourceRange{0, 17}, 41, 41, "buffer", true, true, true};
    const LocalReferenceOriginFact caller_owned{
        SourceRange{25, 11}, SourceRange{18, 20}, 52, 52, "input", true, false, true};
    const LocalReferenceOriginFact different_identity{
        SourceRange{7, 5}, SourceRange{0, 17}, 41, 42, "buffer", true, true, true};

    const std::vector<LocalReferenceOriginFact> facts{
        local, caller_owned, different_identity};
    const auto findings = local_reference_origin_findings(source, facts);
    assert(findings.size() == 1);
    assert(findings[0].rule == "cx.local-reference-origin");
    assert(findings[0].severity == Severity::error);
    assert(findings[0].offset == local.escape_expression.offset);
    assert(findings[0].length == local.escape_expression.length);
    assert(findings[0].message.find("buffer") != std::string::npos);
    assert(findings[0].message.find("byte 7") != std::string::npos);

    const LocalReferenceOriginFact unknown{
        SourceRange{7, 5}, SourceRange{0, 17}, 0, 0, "buffer", true, true, true};
    const auto unknown_findings = local_reference_origin_findings(
        source, std::span<const LocalReferenceOriginFact>(&unknown, 1));
    assert(unknown_findings.empty());

    const LocalReferenceOriginFact invalid_range{
        SourceRange{source.size() + 1, 1}, SourceRange{0, 17}, 41, 41,
        "buffer", true, true, true};
    const auto invalid_findings = local_reference_origin_findings(
        source, std::span<const LocalReferenceOriginFact>(&invalid_range, 1));
    assert(invalid_findings.empty());
    return 0;
}
