#include "config_pattern_explain.hpp"
#include <cassert>
int main() {
    using namespace cx;
    const Json native={{"sources",Json::array({Json{{"regex","src/.*[.]cpp"}},Json("main.cpp")})},
                       {"exclude",Json::array({"src/skip.cpp"})}};
    auto match=explain_native_config_path(native,"sourcesRelease","src\\main.cpp");
    assert(match.at("effectiveField")=="native.sources" && match.at("selected")==true);
    auto skip=explain_native_config_path(native,"sources","./src/skip.cpp");
    assert(skip.at("selected")==false && skip.at("excludeMatches").size()==1);
    auto absent=explain_native_config_path(native,"sources","README.md");
    assert(absent.at("selected")==false && absent.at("includeMatches").empty());
}
