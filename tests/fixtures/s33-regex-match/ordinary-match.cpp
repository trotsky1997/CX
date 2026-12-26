#include <cx/core/regex_match.hpp>
using cx::ByteBuffer;
using cx::RegexProgram;
using cx::RegexMatchResult;
using cx::RegexMatchMode;
using cx::RegexMatchStatus;
bool copy_bytes(const char* text,int n,ByteBuffer& out){
    out.clear();
    for(int i=0;i<n;++i)if(!out.try_append(static_cast<unsigned int>(static_cast<unsigned char>(text[i]))))return false;
    return true;
}
bool compile(const char* text,int n,RegexProgram& program){
    ByteBuffer pattern;if(!copy_bytes(text,n,pattern))return false;
    cx::RegexCompileResult report;
    return cx::compile_regex(pattern,program,report)==cx::RegexCompileStatus::ok&&
           report.status==cx::RegexCompileStatus::ok&&program.size()>0;
}
bool result_span(const RegexProgram& program,const ByteBuffer& input,RegexMatchMode mode,int begin,int end){
    RegexMatchResult result;
    auto status=cx::match_regex(program,input,mode,result);
    if(status!=result.status||result.program_checks!=static_cast<unsigned int>(program.size()))return false;
    if(result.state_visits>static_cast<unsigned int>(program.size()*(input.size()+1))||
       result.epsilon_visits>result.state_visits||result.transition_matches>result.transition_checks||
       result.input_bytes>static_cast<unsigned int>(input.size())||result.work_steps>32768u)return false;
    if(begin<0)return status==RegexMatchStatus::no_match&&result.begin==-1&&result.end==-1;
    return status==RegexMatchStatus::matched&&result.begin==begin&&result.end==end;
}
int main(){
    ByteBuffer input;
    RegexProgram alternative;
    if(!compile("a|aa",4,alternative)||!copy_bytes("baaa",4,input)||
       !result_span(alternative,input,RegexMatchMode::search,1,3)||
       !result_span(alternative,input,RegexMatchMode::prefix,-1,-1))return 1;
    if(!copy_bytes("aa",2,input)||!result_span(alternative,input,RegexMatchMode::full,0,2))return 2;
    RegexMatchResult baseline;
    if(cx::match_regex(alternative,input,RegexMatchMode::full,baseline)!=RegexMatchStatus::matched||
       baseline.work_steps==0u||baseline.transition_checks==0u||baseline.epsilon_visits==0u)return 3;
    RegexMatchResult bounded;
    if(cx::match_regex(alternative,input,RegexMatchMode::full,bounded,baseline.work_steps-1u)!=RegexMatchStatus::budget_exceeded||
       bounded.begin!=-1||bounded.end!=-1||bounded.work_steps!=baseline.work_steps-1u)return 4;
    RegexProgram star;
    if(!compile("a*",2,star)||!copy_bytes("aaab",4,input)||
       !result_span(star,input,RegexMatchMode::prefix,0,3)||
       !result_span(star,input,RegexMatchMode::full,-1,-1))return 5;
    if(!copy_bytes("baaa",4,input)||!result_span(star,input,RegexMatchMode::search,0,0))return 6;
    RegexProgram anchored;
    if(!compile("^a?$",4,anchored))return 7;
    input.clear();
    if(!result_span(anchored,input,RegexMatchMode::full,0,0)||
       !copy_bytes("a",1,input)||!result_span(anchored,input,RegexMatchMode::search,0,1)||
       !copy_bytes("ba",2,input)||!result_span(anchored,input,RegexMatchMode::search,-1,-1))return 8;
    RegexProgram tail;
    if(!compile("a$",2,tail)||!copy_bytes("aba",3,input)||
       !result_span(tail,input,RegexMatchMode::search,2,3))return 9;
    RegexProgram epsilon_cycle;
    if(!compile("(a?)*",5,epsilon_cycle)||!copy_bytes("aaa",3,input)||
       !result_span(epsilon_cycle,input,RegexMatchMode::full,0,3))return 10;
    RegexProgram dot;
    if(!compile(".",1,dot))return 11;
    input.clear();if(!input.try_append(0u)||!result_span(dot,input,RegexMatchMode::full,0,1))return 12;
    input.clear();if(!input.try_append(10u)||!result_span(dot,input,RegexMatchMode::full,-1,-1))return 13;
    input.clear();if(!input.try_append(13u)||!result_span(dot,input,RegexMatchMode::full,0,1))return 14;
    RegexProgram empty;RegexMatchResult invalid;
    if(cx::match_regex(empty,input,RegexMatchMode::full,invalid)!=RegexMatchStatus::invalid_program||
       invalid.begin!=-1||invalid.end!=-1||invalid.work_steps!=0u)return 15;
    return 42;
}
