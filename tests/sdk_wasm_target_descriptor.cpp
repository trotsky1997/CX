// SPDX-License-Identifier: Apache-2.0
#include "sdk_profile_materials.hpp"
#include <cassert>
int main() {
    using cx::Json;
    using cx::string;
    const Json valid = {{"format","cx-target/1"},{"target","wasm32-wasi"},
                        {"entry","bin/clang++"},{"runner","bin/wasmtime"},
                        {"targets",cx::Strings{"wasm32-wasi","wasm32-wasip2",
                                             "wasm32-wasip3","wasm32-unknown-unknown"}}};
    auto check = [&](const Json &doc, const string &target = "wasm32-wasip2") {
        cx::sdk_require_wasm_target_descriptor(doc,target,"wasm32-wasi","bin/clang++","bin/wasmtime");
    };
    check(valid); check(valid, "wasm32-wasip3");
    auto rejects = [&](const Json &doc) {
        bool rejected=false;
        try { check(doc); }
        catch(const cx::internal::Failure &e) {
            assert(e.code=="target");
            assert(string(e.what())=="this target pack cannot build for wasm32-wasip2");
            rejected=true;
        }
        assert(rejected);
    };
    rejects(Json::array());
    for(const char *key : {"format","target","entry","runner","targets"}) {
        auto doc=valid; doc.erase(key); rejects(doc);
        doc=valid; doc[key]=nullptr; rejects(doc);
        doc=valid; doc[key]=5; rejects(doc);
    }
    auto doc=valid;
    doc["targets"][0]=false; rejects(doc);
    doc=valid; doc["targets"].push_back("unknown"); rejects(doc);
    doc=valid; std::swap(doc["targets"][0],doc["targets"][1]); rejects(doc);
    doc=valid; doc["targets"].erase(doc["targets"].begin()); rejects(doc);
    doc=valid; doc["entry"]="bin/other"; rejects(doc);
}
