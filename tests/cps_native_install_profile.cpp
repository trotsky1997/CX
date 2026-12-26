// SPDX-License-Identifier: Apache-2.0
#include "cps_native_install_profile.hpp"
#include <cassert>
using namespace cx;
int main(){
    assert(native_cps_relative(Path("include/headers/api.hpp")));
    assert(!native_cps_relative(Path("../secret")));
    assert(!native_cps_relative(Path("/usr/include/secret")));
    assert(!native_cps_relative(Path("include/../secret")));
    assert(!native_cps_relative(Path("lib\\secret")));
    assert(native_cps_prefix_relative("@prefix@/include")==Path("include"));
    auto reject=[](const string& spelling){
        try{(void)native_cps_prefix_relative(spelling);assert(false);}
        catch(const internal::Failure& e){assert(e.code=="cps-material");}
    };
    reject("@prefix@/../outside");reject("/usr/local/include");reject("@prefix@");
    assert(!native_cps_archive_valid(""));
    assert(!native_cps_archive_valid("!<thin>\n"));
    assert(!native_cps_archive_valid("!<arch>\n"));
    assert(!native_cps_archive_valid("!<arch>\ntruncated"));
}

