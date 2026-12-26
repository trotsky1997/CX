// SPDX-License-Identifier: Apache-2.0
#include <cx/core/scalar_regex.hpp>
int scalar_regex_unit(){
    cx::ScalarRegex re;
    cx::ByteBuffer pattern;cx::ByteBuffer input;
    cx::RegexCompileResult c;cx::RegexMatchResult m;
    if(re.ready()||re.state_count()!=0||re.pattern_capacity()!=64||re.input_capacity()!=64||
       re.state_capacity()!=64||re.match_budget_capacity()!=32768u)return 1;
    if(re.search(input,m)!=cx::RegexMatchStatus::invalid_program||m.begin!=-1||m.end!=-1)return 2;
    if(!pattern.try_append(97u)||re.compile(pattern,c)!=cx::RegexCompileStatus::ok||
       !re.ready()||re.state_count()!=2||c.states!=2||c.bytes_examined!=1||c.error_offset!=-1)return 3;
    if(!input.try_append(97u)||re.full_match(input,m)!=cx::RegexMatchStatus::matched||
       !m.matched()||m.begin!=0||m.end!=1)return 4;
    // Actual simple-state execution receipt: validation two, closure
    // offers/pops four, one read and one consuming transition check.
    if(m.program_checks!=2u||m.state_visits!=2u||m.epsilon_visits!=0u||
       m.transition_checks!=1u||m.transition_matches!=1u||m.input_bytes!=1u||m.work_steps!=8u)return 5;
    if(re.full_match(input,m,0u)!=cx::RegexMatchStatus::budget_exceeded||
       m.work_steps!=0u||m.begin!=-1||m.end!=-1||m.matched())return 6;
    pattern.clear();
    if(!pattern.try_append(97u)||!pattern.try_append(124u)||!pattern.try_append(97u)||
       !pattern.try_append(97u)||re.compile(pattern,c)!=cx::RegexCompileStatus::ok)return 7;
    input.clear();
    if(!input.try_append(122u)||!input.try_append(97u)||!input.try_append(97u)||!input.try_append(98u))return 8;
    if(re.search(input,m)!=cx::RegexMatchStatus::matched||m.begin!=1||m.end!=3)return 9;
    if(re.prefix_match(input,m)!=cx::RegexMatchStatus::no_match||m.begin!=-1||m.end!=-1)return 10;
    if(re.full_match(input,m)!=cx::RegexMatchStatus::no_match||m.begin!=-1||m.end!=-1)return 11;
    int original_states=re.state_count();
    pattern.clear();
    if(!pattern.try_append(97u)||!pattern.try_append(42u)||!pattern.try_append(42u)||
       re.compile(pattern,c)!=cx::RegexCompileStatus::invalid_syntax||c.error_offset!=2||
       re.state_count()!=original_states)return 12;
    if(re.search(input,m)!=cx::RegexMatchStatus::matched||m.begin!=1||m.end!=3)return 13;
    pattern.clear();
    for(int i=0;i<64;++i)if(!pattern.try_append(97u))return 14;
    if(pattern.try_append(97u)||re.compile(pattern,c)!=cx::RegexCompileStatus::budget_exhausted||
       c.error_offset!=64||c.states!=64||re.state_count()!=original_states)return 15;
    if(re.search(input,m)!=cx::RegexMatchStatus::matched||m.begin!=1||m.end!=3)return 16;
    pattern.clear();
    if(!pattern.try_append(97u)||!pattern.try_append(42u)||re.compile(pattern,c)!=cx::RegexCompileStatus::ok)return 17;
    input.clear();
    for(int i=0;i<64;++i)if(!input.try_append(97u))return 18;
    if(input.try_append(97u)||re.full_match(input,m)!=cx::RegexMatchStatus::matched||m.begin!=0||m.end!=64||
       m.input_bytes!=64u)return 19;
    if(re.search(input,m,16u)!=cx::RegexMatchStatus::budget_exceeded||m.work_steps!=16u||
       m.begin!=-1||m.end!=-1)return 20;
    return 0;
}

