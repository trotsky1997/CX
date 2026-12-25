#include <cx/regex/compiled_pattern.hpp>
#include <cassert>
int main(){
    using namespace cx;
    auto pattern=TextView::check("(ab)+"),input=TextView::check("xxababyy");
    assert(pattern&&input);
    auto ecma=CompiledPattern::compile(*pattern);
    auto linear=CompiledPattern::compile(*pattern,{RegexEngine::linear});
    assert(ecma&&linear&&ecma->captures_supported()&&!linear->captures_supported());
    auto a=ecma->search(*input),b=linear->search(*input);
    assert(a&&*a&&b&&*b&&(**a).whole.begin==2&&(**b).whole.end==6);
    assert((**a).groups.size()==1&&(**b).groups.empty());
    std::stop_source stopped;stopped.request_stop();
    const auto tok=stopped.get_token();
    for (auto* p : {&*ecma, &*linear}) {
        for (const auto& result : {p->search(*input,0,tok), p->full_match(*input,tok)}) {
            assert(!result);
            if (p->engine()==RegexEngine::linear)
                assert(std::get<LinearRegexError>(result.error()).code==LinearRegexErrorCode::cancelled);
            else assert(std::get<RegexError>(result.error()).code==RegexErrorCode::cancelled);
        }
        CompiledPatternOptions limits; limits.engine=p->engine(); limits.common.max_input_bytes=2;
        auto limited=CompiledPattern::compile(*pattern,limits); assert(limited);
        auto failure=limited->search(*input); assert(!failure);
        if (p->engine()==RegexEngine::linear) assert(std::get<LinearRegexError>(failure.error()).code==LinearRegexErrorCode::input_limit);
        else assert(std::get<RegexError>(failure.error()).code==RegexErrorCode::input_limit);
    }
}
