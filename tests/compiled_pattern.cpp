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
    assert(!linear->search(*input,0,stopped.get_token()));
}
