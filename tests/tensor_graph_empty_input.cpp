// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
using namespace cx;
int main() {
    Options options;
    options.tensor_backend="cpu";
    auto make_node=[](const char *id,const char *op,Json shape,Json values) {
        return Json{{"id",id},{"op",op},{"shape",std::move(shape)},{"values",std::move(values)}};
    };
    const auto empty=Json::array();
    const auto make_request=[](Json node) {
        return Json{{"nodes",Json::array({std::move(node)})},{"outputs",Json::array({"x"})}};
    };
    for(const char *kind : {"input","constant"}) {
        for(const Json &shape:{Json::array({0,3}),Json::array({2,0}),Json::array({2,0,3})}) {
            const auto actual=tensor_graph_request(options,make_request(make_node("x",kind,shape,empty)));
            assert(actual["backend"]=="cpu");
            assert(actual["outputs"][0]["shape"]==shape);
            assert(actual["outputs"][0]["values"]==empty);
        }
    }
    const Json matmul={{"nodes",Json::array({
        make_node("a","input",Json::array({2,0}),empty),
        make_node("b","constant",Json::array({0,3}),empty),
        Json{{"id","out"},{"op","matmul"},{"inputs",Json::array({"a","b"})}}
    })},{"outputs",Json::array({"out"})}};
    const auto actual=tensor_graph_request(options,matmul);
    assert(actual["outputs"][0]["shape"]==Json::array({2,3}));
    assert(actual["outputs"][0]["values"]==Json::array({0,0,0,0,0,0}));
    auto rejects=[&](const Json &doc,const char *message) {
        bool rejected=false;
        try {(void)tensor_graph_request(options,doc);}
        catch(const internal::Failure &e) {
            assert(e.code=="tensor-input");
            assert(string(e.what())==message);
            rejected=true;
        }
        assert(rejected);
    };
    rejects(make_request(make_node("x","input",Json::array({2,0}),Json::array({1}))),"flat values do not match shape");
    rejects(make_request(make_node("x","input",Json::array({0,3}),1)),"expected flat values for shape");
    rejects(make_request(make_node("x","input",Json::array({0,1048577}),empty)),"expected a bounded nonnegative integer");
    rejects(make_request(make_node("x","input",Json::array({1024,1025}),empty)),"invalid or oversized tensor shape");
    rejects(make_request(Json{{"id","x"},{"op","input"},{"value",empty}}),"empty or oversized tensor dimension");
}
