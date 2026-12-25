// SPDX-License-Identifier: Apache-2.0
#include "../src/native_cxc_profile.hpp"
#include <cassert>
int main() {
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
}
