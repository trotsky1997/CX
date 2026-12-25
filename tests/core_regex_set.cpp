// SPDX-License-Identifier: Apache-2.0
#include <cx/regex/set.hpp>

#include <array>
#include <cassert>
#include <string_view>

using namespace cx;

int main() {
    const auto p1 = TextView::check("cat");
    const auto p2 = TextView::check("dog");
    const auto text = TextView::check("a dog and cat");
    assert(p1 && p2 && text);
    const std::array clauses{
        RegexSetClauseSpec{"animal.cat", *p1, RegexSetEngine::linear},
        RegexSetClauseSpec{"animal.dog", *p2, RegexSetEngine::ecmascript}
    };
    auto set = RegexSet::compile(clauses);
    assert(set && set->size() == 2);
    auto any = set->match(*text, RegexSetMode::any, RegexSetOperation::search);
    assert(any && any->matched && any->clause_ids.size() == 1);
    auto all = set->match(*text, RegexSetMode::all, RegexSetOperation::search);
    assert(all && all->matched && all->clause_ids.size() == 2);
    assert(all->first_range && all->first_range->begin == 2 && all->first_range->end == 5);

    const std::array full_clauses{
        RegexSetClauseSpec{"whole", *p1, RegexSetEngine::linear}
    };
    auto full_set = RegexSet::compile(full_clauses);
    const auto cat = TextView::check("cat");
    assert(full_set && cat);
    auto full = full_set->match(*cat, RegexSetMode::all, RegexSetOperation::full_match);
    assert(full && full->matched && full->clause_ids.size() == 1);

    auto cancelled = full_set->match(*cat, RegexSetMode::any,
                                     RegexSetOperation::search,
                                     std::stop_source{}.get_token());
    assert(cancelled && cancelled->matched);
    assert(any->first_range && any->first_range->begin == 10);
    assert(all->clause_ids[0] == "animal.cat" && all->clause_ids[1] == "animal.dog");
    const std::array tied{RegexSetClauseSpec{"long", *TextView::check("ca"), RegexSetEngine::ecmascript},
                          RegexSetClauseSpec{"short", *TextView::check("c"), RegexSetEngine::linear}};
    auto tie=RegexSet::compile(tied); assert(tie); auto both=tie->match(*cat,RegexSetMode::all);
    assert(both && both->first_range->end==2);
    std::stop_source stop; stop.request_stop();
    auto ecancel=tie->match(*cat,RegexSetMode::all,RegexSetOperation::search,stop.get_token());
    assert(!ecancel && ecancel.error().regex_error.code==RegexErrorCode::cancelled);
    return 0;
}
