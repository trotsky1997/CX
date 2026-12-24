#include "../src/cxlint_nodiscard_contract.hpp"

#include <array>
#include <cassert>
#include <limits>
#include <string_view>

using namespace cx::lint;

int main() {
    constexpr std::string_view source = "check();\n(void)check();\nint x = check();\n";
    constexpr NnodiscardContractFact ignored{
        {0, 7}, {0, 8}, ResultContract::nodiscard, ResultUse::discarded,
        true, true, true};
    constexpr NnodiscardContractFact explicit_discard{
        {15, 7}, {9, 14}, ResultContract::nodiscard,
        ResultUse::explicitly_discarded, true, true, true};
    constexpr NnodiscardContractFact consumed{
        {32, 7}, {24, 16}, ResultContract::nodiscard, ResultUse::consumed,
        true, true, false};
    const std::array facts{ignored, explicit_discard, consumed};
    const auto findings = nodiscard_contract_findings(source, facts);
    assert(findings.size() == 1);
    assert(findings[0].rule == nodiscard_contract_rule);
    assert(findings[0].severity == Severity::warning);
    assert(findings[0].offset == 0 && findings[0].length == 7);
    assert(source.substr(findings[0].offset, findings[0].length) == "check()");
    assert(!findings[0].edit);

    auto explained = ignored;
    explained.reason = "The result controls transaction completion";
    const std::array explained_facts{explained};
    const auto explained_findings = nodiscard_contract_findings(source, explained_facts);
    assert(explained_findings.size() == 1);
    assert(explained_findings[0].message == "Discarded result marked nodiscard. The result controls transaction completion");
    assert(!explained_findings[0].edit);

    auto mandatory = ignored;
    mandatory.contract = ResultContract::mandatory_handling;
    const std::array required{mandatory};
    const auto required_findings = nodiscard_contract_findings(source, required);
    assert(required_findings.size() == 1);
    assert(required_findings[0].rule == nodiscard_contract_rule);
    assert(!required_findings[0].edit);

    auto unknown_contract = ignored;
    unknown_contract.contract = ResultContract::unknown;
    auto ordinary = ignored;
    ordinary.contract = ResultContract::ordinary;
    auto unknown_use = ignored;
    unknown_use.use = ResultUse::unknown;
    auto untrusted = ignored;
    untrusted.declared_by_provider = false;
    auto void_result = ignored;
    void_result.nonvoid_result = false;
    auto nested = ignored;
    nested.standalone_expression_statement = false;
    auto outside = ignored;
    outside.expression = {8, 7};
    auto empty = ignored;
    empty.expression.length = 0;
    auto overflow = ignored;
    overflow.statement = {1, std::numeric_limits<std::size_t>::max()};
    auto bad_offset = ignored;
    bad_offset.expression.offset = std::numeric_limits<std::size_t>::max();
    const std::array omitted{unknown_contract, ordinary, unknown_use, untrusted,
                             void_result, nested, outside, empty, overflow, bad_offset};
    assert(nodiscard_contract_findings(source, omitted).empty());
    assert(nodiscard_contract_findings({}, facts).empty());
    assert(nodiscard_contract_findings(source, {}).empty());
}
