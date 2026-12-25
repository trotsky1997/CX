// SPDX-License-Identifier: Apache-2.0
#include "sdk_native_descriptor.hpp"
#include <cassert>
int main() {
    using cx::Json; using cx::string;
    const Json windows={{"format","cx-target/1"},{"target","windows-x64-gnu"},
                        {"entry","bin/cxc"},{"triple","x86_64-w64-mingw32"},{"runner","external"}};
    const Json arm={{"format","cx-target/1"},{"target","linux-arm64"},
                    {"entry","bin/aarch64-linux-gnu-g++-16"},{"runner","bin/qemu-aarch64-static"}};
    cx::sdk_require_native_cross_descriptor(windows,"windows-x64-gnu",true);
    cx::sdk_require_native_cross_descriptor(arm,"linux-arm64",false);
    auto rejects=[](const Json &doc,const string &target,bool win) {
        bool rejected=false;
        try {cx::sdk_require_native_cross_descriptor(doc,target,win);}
        catch(const cx::internal::Failure &e) {
            assert(e.code=="target");
            assert(string(e.what())=="this target pack cannot build for "+target);
            rejected=true;
        }
        assert(rejected);
    };
    for(const char *key:{"format","target","entry","triple","runner"}) {
        auto doc=windows;doc.erase(key);rejects(doc,"windows-x64-gnu",true);
        doc=windows;doc[key]=false;rejects(doc,"windows-x64-gnu",true);
    }
    for(const char *key:{"format","target","entry","runner"}) {
        auto doc=arm;doc.erase(key);rejects(doc,"linux-arm64",false);
        doc=arm;doc[key]=nullptr;rejects(doc,"linux-arm64",false);
    }
    rejects(windows,"linux-arm64",false);
    rejects(arm,"windows-x64-gnu",true);
    auto doc=arm;doc["target"]="linux-x64";rejects(doc,"linux-x64",false);
    doc=windows;doc["triple"]="x86_64-unknown-linux-gnu";rejects(doc,"windows-x64-gnu",true);
    rejects(Json::array(),"linux-arm64",false);
}
