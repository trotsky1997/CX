// SPDX-License-Identifier: Apache-2.0
#include "../src/native_cxc_profile.hpp"
#include <cassert>
#include <fstream>
int main(int argc, char** argv) {
    using namespace cx;
    auto identity=Json::parse(R"({"schema":"cxc.driver.v1","available":true,"version":"0.1.0","backend":"native","backendSelection":{"selected":"native"},"inProcess":true,"gnuDriver":null,"targetSelection":{"selected":"linux","status":"known","pointerBytes":8,"longBytes":8}})");
    auto valid=native_cxc_identity(identity,"linux-x64");
    assert(valid && valid->version=="0.1.0" && valid->triple=="x86_64-linux");
    assert(!native_cxc_identity(identity,"linux-arm64"));
    auto invalid=[&](auto path,auto value){auto copy=identity;copy[Json::json_pointer(path)]=value;assert(!native_cxc_identity(copy,"linux-x64"));};
    invalid("/backend","gcc"); invalid("/backendSelection/selected","gcc");
    invalid("/gnuDriver","/usr/bin/g++"); invalid("/inProcess",false);
    invalid("/available",false); invalid("/version",17);
    invalid("/targetSelection/pointerBytes",4); invalid("/targetSelection/status","unknown");
    invalid("/targetSelection/selected","windows");
    identity.erase("gnuDriver"); assert(!native_cxc_identity(identity,"linux-x64"));

    auto profile=Json{{"backend","native"},{"frontend","CXCfronted"},{"safetyFrontend","cxc.native.safety.v1"},{"safetyScope","native-scalar-scope-v1"},{"fullStrict",false}};
    assert(native_scalar_strict_capability(profile));
    profile["fullStrict"]=true;assert(!native_scalar_strict_capability(profile));
    auto policy=Json::parse(R"({"kind":"policy","schema":"cxc.native.safety.v1","mode":1,"backend":"native","frontend":"CXCfronted","scope":"native-scalar-scope-v1","fullStrict":false})");
    auto summary=Json::parse(R"({"kind":"summary","functions":2,"unsafe":0,"errors":0,"initializedFunctions":2,"initializationPartitions":2,"accepted":true})");
    auto rows=[](const Json& p,const Json& s){return p.dump()+"\n"+s.dump()+"\n";};
    assert(native_scalar_strict_report(rows(policy,summary)));
    assert(!native_scalar_strict_report(""));
    assert(!native_scalar_strict_report(policy.dump()));
    assert(!native_scalar_strict_report(rows(policy,summary)+"{}\n"));
    assert(!native_scalar_strict_report(policy.dump()+"\n{broken"));
    assert(!native_scalar_strict_report(string(1024*1024+1,'x')));
    auto bad_policy=[&](const char* key,auto value){auto p=policy;p[key]=value;assert(!native_scalar_strict_report(rows(p,summary)));};
    bad_policy("schema","cxc.safety.v1");bad_policy("backend","gcc");bad_policy("frontend","other");
    bad_policy("mode",0);bad_policy("scope","full");bad_policy("fullStrict",true);
    auto bad_summary=[&](const char* key,auto value){auto t=summary;t[key]=value;assert(!native_scalar_strict_report(rows(policy,t)));};
    bad_summary("errors",1);bad_summary("unsafe",1);bad_summary("accepted",false);
    bad_summary("initializedFunctions",1);bad_summary("functions",0);bad_summary("functions","2");
    assert(!native_scalar_strict_report(policy.dump()+"\n"+Json{{"kind","diagnostic"},{"unsupported",true}}.dump()+"\n"+summary.dump()));

    if(argc==3) {
        auto raw=[](const char* name) {
            std::ifstream input(name,std::ios::binary);
            return string(std::istreambuf_iterator<char>(input),{});
        };
        assert(native_scalar_strict_report(raw(argv[1])));
        assert(!native_scalar_strict_report(raw(argv[2])));
    } else assert(argc==1);
}
