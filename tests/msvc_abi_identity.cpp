// SPDX-License-Identifier: Apache-2.0
#include "msvc_backend.hpp"
#include <cassert>
int main() {
    using namespace cx;
    Json input={{"target","x64"},{"family","msvc"},{"toolsetVersion","14.40.33807"},
                {"runtime","MT"},{"packages",Json::array({
                    Json{{"name","Acme SDK"},{"libraryKind","static"},{"path","lib/Acme SDK.lib"}}
                })}};
    const auto result=msvc::abi_profile(input);
    assert(result.at("abi").at("toolsetVersion") == "14.40.33807");
    assert(result.at("packages")[0].at("name") == "Acme SDK");
    assert(result.at("packages")[0].at("path") == "lib/Acme SDK.lib");
    assert(result.at("compatibility").at("abiProven") == false);
    auto custom=input; custom["toolsetVersion"]="v143-preview";
    assert(msvc::abi_profile(custom).at("abi").at("toolsetVersion") == "v143-preview");
    auto rejects=[](const Json &doc,const string &message) {
        bool rejected=false;
        try { (void)msvc::abi_profile(doc); }
        catch(const internal::Failure &e) {
            assert(e.code == "invalid-abi-profile");
            assert(message==e.what()); rejected=true;
        }
        assert(rejected);
    };
    for(const char *key : {"target","family","toolsetVersion","runtime"}) {
        auto doc=input; doc[key]=" \t\r\n\v\f";
        rejects(doc,string("request.")+key+" must not be blank");
    }
    for(const char *key : {"name","libraryKind"}) {
        auto doc=input; doc["packages"][0][key]=" \t\r\n\v\f";
        rejects(doc,string("packages[0].")+key+" must not be blank");
    }
    auto doc=input; doc["toolsetVersion"]="";
    rejects(doc,"request.toolsetVersion must not be empty");
    doc=input; doc["packages"][0]["name"]=nullptr;
    rejects(doc,"packages[0].name must be a string");
}
