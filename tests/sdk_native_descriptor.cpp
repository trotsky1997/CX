// SPDX-License-Identifier: Apache-2.0
#include "sdk_native_descriptor.hpp"
#include <cassert>
int main() {
    using cx::Json; using cx::string;
    const Json linux_sdk={{"platform","linux-x64"},{"format","cx-sdk/1"},{"entry","bin/cx"},{"files",Json::object()}};
    const Json windows={{"platform","windows-x64-gnu"},{"format","cx-sdk/1"},{"entry","bin/cx.exe"},{"files",Json::object()}};
    cx::sdk_require_host_descriptor(linux_sdk,"linux-x64");
    cx::sdk_require_native_descriptor(linux_sdk,"linux-x64","bin/cx");
    cx::sdk_require_host_descriptor(windows,"windows-x64-gnu");
    cx::sdk_require_native_descriptor(windows,"windows-x64-gnu","bin/cx.exe");
    auto rejects=[](auto call,const char *message) {
        bool rejected=false;
        try { call(); }
        catch(const cx::internal::Failure &e) {
            assert(e.code=="sdk"); assert(string(e.what())==message); rejected=true;
        }
        assert(rejected);
    };
    auto bad_host=[&](const Json &doc) {
        rejects([&]{cx::sdk_require_host_descriptor(doc,"linux-x64");},"an SDK for linux-x64 is required");
    };
    auto bad_native=[&](const Json &doc) {
        rejects([&]{cx::sdk_require_native_descriptor(doc,"linux-x64","bin/cx");},"use a native CX SDK for linux-x64");
    };
    bad_host(Json::array()); bad_host(windows); bad_native(Json::array()); bad_native(windows);
    for(const char *key:{"platform","files"}) {
        auto doc=linux_sdk; doc.erase(key); bad_host(doc);
        doc=linux_sdk; doc[key]=nullptr; bad_host(doc);
        doc=linux_sdk; doc[key]=Json::array(); bad_host(doc);
    }
    for(const char *key:{"format","entry"}) {
        auto doc=linux_sdk; doc.erase(key); bad_native(doc);
        doc=linux_sdk; doc[key]=nullptr; bad_native(doc);
        doc=linux_sdk; doc[key]=5; bad_native(doc);
    }
    auto doc=linux_sdk;doc["format"]="cx-target/1";bad_native(doc);
}
