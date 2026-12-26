// SPDX-License-Identifier: Apache-2.0
#include <cx/core/regex_match.hpp>
#include <cassert>
#include <cstdio>
using namespace cx;
template<unsigned int N> ByteBuffer bytes(const char (&text)[N]){
    ByteBuffer output;for(unsigned int i=0;i+1<N;++i)assert(output.try_append(static_cast<unsigned char>(text[i])));
    return output;
}
template<unsigned int N> RegexProgram compile(const char (&text)[N]){
    RegexProgram p;RegexCompileResult report;
    assert(compile_regex(bytes(text),p,report)==RegexCompileStatus::ok&&report.status==RegexCompileStatus::ok&&p.size()>0);return p;
}
void expect(const RegexProgram& p,const ByteBuffer& b,RegexMatchMode m,int from,int to){
    RegexMatchResult r;
    auto status=match_regex(p,b,m,r);
    assert(status==r.status&&r.begin==from&&r.end==to);
    assert(status==(from<0?RegexMatchStatus::no_match:RegexMatchStatus::matched));
    assert(r.program_checks==static_cast<unsigned>(p.size()));
    assert(r.state_visits<=static_cast<unsigned>(p.size()*(b.size()+1)));
    assert(r.epsilon_visits<=r.state_visits&&r.transition_matches<=r.transition_checks);
    assert(r.input_bytes<=static_cast<unsigned>(b.size())&&r.work_steps<=32768);
}
int main(){
    const auto p=compile("a|aa");
    expect(p,bytes("baaa"),RegexMatchMode::search,1,3);
    expect(p,bytes("aaaa"),RegexMatchMode::prefix,0,2);
    expect(p,bytes("aaa"),RegexMatchMode::full,-1,-1);
    const auto star=compile("(a?)*");
    expect(star,bytes(""),RegexMatchMode::full,0,0);
    expect(star,bytes("aaa"),RegexMatchMode::full,0,3);
    expect(star,bytes("baaa"),RegexMatchMode::search,0,0);
    const auto end=compile("a$");
    expect(end,bytes("aba"),RegexMatchMode::search,2,3);
    const auto escaped=compile("\\*");
    expect(escaped,bytes("*"),RegexMatchMode::full,0,1);
    const auto dot=compile(".");
    unsigned accepted=0,rejected=0;
    for(unsigned b=0;b<256;++b){
        ByteBuffer in;assert(in.try_append(b));
        RegexMatchResult r;
        auto status=match_regex(dot,in,RegexMatchMode::full,r);
        if(b==10){assert(status==RegexMatchStatus::no_match&&r.begin==-1);++rejected;}
        else {assert(status==RegexMatchStatus::matched&&r.begin==0&&r.end==1);++accepted;}
        assert(r.input_bytes==1&&r.transition_checks==1&&r.transition_matches==(b==10?0u:1u));
    }
    RegexMatchResult r, limited;
    const auto in=bytes("aa");
    assert(match_regex(p,in,RegexMatchMode::full,r)==RegexMatchStatus::matched);
    assert(match_regex(p,in,RegexMatchMode::full,limited,r.work_steps-1)==RegexMatchStatus::budget_exceeded);
    assert(limited.work_steps==r.work_steps-1&&limited.begin==-1&&limited.end==-1);
    assert(match_regex(p,in,RegexMatchMode::full,limited,0)==RegexMatchStatus::budget_exceeded&&limited.work_steps==0);
    RegexProgram invalid;
    assert(match_regex(invalid,in,RegexMatchMode::full,limited)==RegexMatchStatus::invalid_program&&limited.begin==-1);
    assert(accepted==255&&rejected==1);
    std::printf("CORE_REGEX_MATCH_UNIT_PASS dotBytes=256 accepted=%u rejected=%u baselineWork=%u\n",accepted,rejected,r.work_steps);
}
