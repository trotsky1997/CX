// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
using namespace cx;
int main() {
    Options options;
    options.tensor_backend="cpu";
    auto request=[](const char *kind,Json value) {
        return Json{{"nodes",Json::array({Json{{"id","x"},{"op",kind},{"value",std::move(value)}}})},
                    {"outputs",Json::array({"x"})}};
    };
    auto check=[&](const char *kind,Json value,Json shape,Json flat) {
        const auto result=tensor_graph_request(options,request(kind,std::move(value)));
        assert(result["backend"]=="cpu");
        assert(result["outputs"][0]["shape"]==shape);
        assert(result["outputs"][0]["values"]==flat);
    };
    for(const char *kind:{"input","constant"}) {
        check(kind,Json(5),Json::array(),Json::array({5}));
        check(kind,Json::parse("[1,2]"),Json::array({2}),Json::array({1,2}));
        check(kind,Json::parse("[[1,2],[3,4]]"),Json::array({2,2}),Json::array({1,2,3,4}));
        check(kind,Json::parse("[[[1]],[[2]]]"),Json::array({2,1,1}),Json::array({1,2}));
        for(const char *bad:{"[1,[2]]","[1,[2,3]]","[[1],2]","[[1],[2,3]]","[[1],[[2]]]","[1,[[2]]]"} ) {
            bool rejected=false;
            try {(void)tensor_graph_request(options,request(kind,Json::parse(bad)));}
            catch(const internal::Failure &e) {
                assert(e.code=="tensor-input");
                assert(string(e.what())=="tensor must be rectangular");
                rejected=true;
            }
            assert(rejected);
        }
    }
}
