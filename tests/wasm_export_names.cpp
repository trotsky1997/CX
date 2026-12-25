// SPDX-License-Identifier: Apache-2.0
#include "wasm_export_names.hpp"
#include <cassert>
int main() {
    using cx::Json; using cx::Strings;
    assert(cx::wasm_export_names(Json::object()).empty());
    assert(cx::wasm_export_names({{"exports", Json::array()}}).empty());
    const Json declared = {{"exports",Strings{"z1","_foo","add","add"}}};
    assert(cx::wasm_export_names(declared) == (Strings{"_foo","add","z1"}));
    assert(cx::wasm_export_names(declared, {"A","add","z1"}) ==
           (Strings{"A","_foo","add","z1"}));
    auto rejects = [](const Json &doc,const Strings &extra,const cx::string &message) {
        bool rejected=false;
        try { (void)cx::wasm_export_names(doc,extra); }
        catch (const cx::internal::Failure &e) {
            assert(e.code=="wasm");
            assert(message==e.what());
            rejected=true;
        }
        assert(rejected);
    };
    rejects(Json::array(),{}, "wasm configuration must be an object");
    for(const Json &bad : {Json(nullptr),Json(5),Json("add"),Json::object()})
        rejects({{"exports",bad}},{"extra"}, "wasm.exports must be an array of symbol names");
    rejects({{"exports",Json::array({"add", false})}},{},"wasm.exports must contain only string symbol names");
    for(const cx::string &bad : {"","1add","a-b","a,b","a b","a::b","a\n"})
        rejects(Json::object(),{bad},"invalid export name "+bad+". Export an extern \"C\" symbol.");
    rejects({{"exports",Strings{"a,b"}}},{"add"},"invalid export name a,b. Export an extern \"C\" symbol.");
}
