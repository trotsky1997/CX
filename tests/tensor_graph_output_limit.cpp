// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
using namespace cx;
int main() {
    Options options;
    options.tensor_backend="cpu";
    auto fixture=[](std::size_t m,std::size_t n,Json outputs) {
        return Json{{"nodes",Json::array({
            Json{{"id","a"},{"op","input"},{"shape",Json::array({m,1})},{"values",std::vector<int>(m,2)}},
            Json{{"id","b"},{"op","constant"},{"shape",Json::array({1,n})},{"values",std::vector<int>(n,3)}},
            Json{{"id","small"},{"op","constant"},{"value",7}},
            Json{{"id","out"},{"op","matmul"},{"inputs",Json::array({"a","b"})}}
        })},{"outputs",std::move(outputs)}};
    };
    const auto valid=tensor_graph_request(options,fixture(2,3,Json::array({"out"})));
    assert(valid["outputs"][0]["shape"]==Json::array({2,3}));
    assert(valid["outputs"][0]["values"]==Json::array({6,6,6,6,6,6}));
    // A huge but unused branch does not force a backend allocation.
    auto large=fixture(16384,16384,Json::array({"small"}));
    const auto unused=tensor_graph_request(options,large);
    assert(unused["outputs"][0]["shape"]==Json::array());
    assert(unused["outputs"][0]["values"]==Json::array({7}));
    auto reject=[&](const Json& request) {
        bool rejected=false;
        try {(void)tensor_graph_request(options,request);}
        catch(const internal::Failure &e) {
            assert(e.code=="tensor-graph");
            assert(string(e.what())=="output exceeds element limit");
            rejected=true;
        }
        assert(rejected);
    };
    // The shape alone exceeds the existing public cap. The second case
    // would also exceed native allocation limits, but must report the
    // request-level bound before backend execution.
    reject(fixture(1024,1025,Json::array({"out"})));
    large["outputs"]=Json::array({"small","out"});
    reject(large);
}
