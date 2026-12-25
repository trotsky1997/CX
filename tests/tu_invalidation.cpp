// SPDX-License-Identifier: Apache-2.0
#include "../src/tu_invalidation.hpp"
#include <cassert>
int main(){
    using J=nlohmann::json;
    auto inputs=[](const char* local,J modules){return J{{"local",local},{"modules",modules}};};
    auto input=inputs("L",{{"m","1"},{"s","old"}});
    auto same=cx::tu_changes(input,input);
    assert(same.at("known")&&!same.at("localChanged")&&same.at("changedImports").empty());
    auto changed=cx::tu_changes(input,inputs("new",{{"m","2"},{"x","3"}}));
    assert(changed.at("localChanged")&&changed.at("changedImports")==J::array({"m","x","s"}));
    assert(!cx::tu_changes(nullptr,input).at("known"));
    assert(!cx::tu_changes(J{{"local","L"},{"modules",1}},input).at("known"));
}
