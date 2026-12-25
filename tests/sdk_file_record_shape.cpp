// SPDX-License-Identifier: Apache-2.0
#include "sdk_file_record.hpp"
#include <cassert>
#include <limits>
int main() {
    using cx::Json;using cx::string;
    const string key="sdk/usr/lib/libarchive.so";
    auto check=[&](const Json &row){cx::sdk_require_file_record_shape(row,key);};
    check({{"link","libarchive.so.13"}});
    check({{"size",0},{"executable",false}});
    check({{"size",std::numeric_limits<std::uint64_t>::max()},{"executable",true}});
    check({{"size",5},{"executable",false},{"additional",Json::object()}});
    auto rejects=[&](const Json &row,const char *detail) {
        bool failed=false;
        try { check(row); }
        catch(const cx::internal::Failure &e) {
            assert(e.code=="sdk");
            assert(string(e.what())=="invalid SDK file record "+key+": "+detail);
            failed=true;
        }
        assert(failed);
    };
    rejects(Json::array(),"expected an object");
    for(const Json &value:{Json(nullptr),Json(0),Json("")})
        rejects({{"link",value}},"link must be a nonempty string");
    rejects({{"executable",false}},"size must be a nonnegative integer");
    for(const Json &value:{Json(nullptr),Json(-1),Json(1.25),Json("2"),Json(true)})
        rejects({{"size",value},{"executable",false}},"size must be a nonnegative integer");
    rejects({{"size",2}},"executable must be a boolean");
    for(const Json &value:{Json(nullptr),Json(0),Json("yes")})
        rejects({{"size",2},{"executable",value}},"executable must be a boolean");
}
