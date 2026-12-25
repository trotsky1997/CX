#include "cxlint_lifetime_rules.hpp"

#include <cassert>
#include <string_view>
#include <vector>

int main() {
    using namespace cx::lint;

    constexpr std::string_view source = "move(x); return local; make(); acquire();";
    const std::vector<LifetimeFact> facts{
        UseAfterMoveFact{{7, 1}, "x", true, true},
        DanglingReferenceReturnFact{{17, 5}, "local", true, true, true},
        RedundantMoveTemporaryFact{{24, 6}, {24, 6}, true, true, true},
        DiscardedOwningResourceFact{{32, 7}, "Handle", true, true, true}
    };
    const auto findings = lifetime_rule_findings(source, facts);
    assert(findings.size() == 4);
    assert(findings[0].rule == "cx.use-after-move");
    assert(findings[0].offset == 7 && findings[0].length == 1);
    assert(findings[1].rule == "cx.dangling-reference-return");
    assert(findings[1].severity == Severity::error);
    assert(findings[2].rule == "cx.redundant-move-temporary");
    assert(findings[2].edit.has_value());
    assert(findings[2].edit->offset == 24 && findings[2].edit->length == 6);
    assert(findings[2].edit->replacement.empty());
    assert(findings[3].rule == "cx.discarded-owning-resource");
    assert(!findings[3].edit.has_value());

    const std::vector<LifetimeFact> unproved{
        RedundantMoveTemporaryFact{{24, 6}, {24, 6}, true, true, false},
        UseAfterMoveFact{{7, 1}, "x", true, false},
        DanglingReferenceReturnFact{{17, 5}, "local", true, true, false},
        DiscardedOwningResourceFact{{32, 7}, "Handle", true, false, true}
    };
    const auto unproved_findings = lifetime_rule_findings(source, unproved);
    assert(unproved_findings.size() == 1);
    assert(unproved_findings[0].rule == "cx.redundant-move-temporary" && !unproved_findings[0].edit);

    const std::vector<LifetimeFact> invalid_ranges{
        UseAfterMoveFact{{source.size(), 1}, "x", true, true},
        RedundantMoveTemporaryFact{{24, 6}, {source.size() + 1, 0}, true, true, true}
    };
    assert(lifetime_rule_findings(source, invalid_ranges).empty());

    const std::vector<LifetimeFact> safe_fix_only{
        RedundantMoveTemporaryFact{{24, 6}, {24, 6}, true, true, true},
        RedundantMoveTemporaryFact{{24, 6}, {24, 6}, true, true, false}
    };
    const auto safe_findings = lifetime_rule_findings(source, safe_fix_only);
    assert(safe_findings.size() == 2);
    assert(safe_findings[0].edit.has_value());
    assert(!safe_findings[1].edit.has_value());
    constexpr std::string_view unicode = "move(\xc3\xa9);";
    const std::vector<LifetimeFact> split{
        UseAfterMoveFact{{6,1}, "x", true, true},
        DanglingReferenceReturnFact{{5,1}, "x", true,true,true},
        RedundantMoveTemporaryFact{{0,8}, {5,1}, true,true,true},
        DiscardedOwningResourceFact{{8,0}, "Handle", true,true,true}
    };
    assert(lifetime_rule_findings(unicode, split).empty());
    const std::vector<LifetimeFact> complete{
        UseAfterMoveFact{{5,2}, "x", true,true},
        RedundantMoveTemporaryFact{{0,8}, {0,5}, true,true,false}
    };
    const auto projected = lifetime_rule_findings(unicode, complete);
    assert(projected.size() == 2 && projected[0].offset == 5 && projected[0].length == 2);
    assert(!projected[1].edit);

    const std::vector<LifetimeFact> points{
        DanglingReferenceReturnFact{{5,0},"x",true,true,true,true},
        DanglingReferenceReturnFact{{6,0},"x",true,true,true,true},
        DanglingReferenceReturnFact{{unicode.size(),0},"x",true,true,true,true},
        DanglingReferenceReturnFact{{5,0},"x",true,true,true,false}
    };
    auto point_findings = lifetime_rule_findings(unicode, points);
    assert(point_findings.size() == 1 && point_findings[0].offset == 5 && point_findings[0].length == 0);
    assert(!point_findings[0].edit);

}
