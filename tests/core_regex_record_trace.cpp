// SPDX-License-Identifier: Apache-2.0
#include <cx/regex/stream_matches.hpp>
#include <cx/regex/set.hpp>
#include <array>
#include <cassert>
#include <iostream>
int main() {
    using namespace cx;
    auto t=[](std::string_view s){return *TextView::check(s);};
    auto p=CompiledPattern::compile(t("(é)(x)?")); assert(p);
    StreamMatches records(std::move(*p));
    std::string bytes="aé\nbéx"; std::vector<std::size_t> emitted, starts; unsigned tails=0;
    auto observe=[&](const auto& rows, std::size_t bytes_seen) {
        assert(rows); for(const auto& r:*rows) {
            assert(r.matches.size()==1); emitted.push_back(bytes_seen);
            const auto& m=r.matches.front(); starts.push_back(r.source_offset+m.whole.begin);
            assert(m.groups.size()==2); tails+=m.groups[1].matched;
        }
    };
    for(std::size_t i=0;i<bytes.size();++i) observe(records.feed(std::string_view(bytes).substr(i,1)),i+1);
    observe(records.finish(),bytes.size()); assert((emitted==std::vector<std::size_t>{4,8}));
    assert((starts==std::vector<std::size_t>{1,5}) && tails==1);
    RegexSetClauseSpec small{"small",t("b"),RegexSetEngine::linear};small.linear_options.max_input_bytes=1;
    const std::array clauses{RegexSetClauseSpec{"good",t("a")},small}; auto set=RegexSet::compile(clauses);assert(set);
    auto any=set->match(t("ab")); auto all=set->match(t("ab"),RegexSetMode::all);
    assert(any && any->clause_ids.front()=="good"); assert(!all && all.error().clause_id=="small");
    assert(all.error().linear_error.code==LinearRegexErrorCode::input_limit);
    std::cout<<"feed_bytes="<<emitted[0]<<','<<emitted[1]<<" absolute="<<starts[0]<<','<<starts[1]
             <<" optional="<<tails<<" any="<<any->clause_ids.front()<<" all_limit="<<all.error().clause_id<<'\n';
}
