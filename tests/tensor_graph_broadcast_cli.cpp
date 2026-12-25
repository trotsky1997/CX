// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
using namespace cx;
int main() {
    Options options;
    options.tensor_backend="cpu";
    const auto weighted=Json::parse(R"({
      "nodes":[{"id":"x","op":"input","value":[[1,2]]},
               {"id":"e","op":"input","value":[[3,4]]},
               {"id":"b","op":"broadcast_to","shape":[3,2],"inputs":["x"]},
               {"id":"empty","op":"broadcast_to","shape":[0,2],"inputs":["e"]},
               {"id":"seed","op":"constant","shape":[3,2],"values":[1,2,3,4,5,6]},
               {"id":"weighted","op":"mul","inputs":["b","seed"]},
               {"id":"a","op":"sum","inputs":["weighted"]},
               {"id":"zero","op":"sum","inputs":["empty"]},
               {"id":"loss","op":"add","inputs":["a","zero"]}],
      "outputs":["b","empty","loss","b"],"gradients":{"loss":"loss","wrt":["x","e"]}})");
    const auto result=tensor_graph_request(options,weighted);
    assert(result["backend"]=="cpu");
    const auto& out=result["outputs"];
    assert(out[0]["shape"]==Json::array({3,2}) && out[0]["values"]==Json::array({1,2,1,2,1,2}));
    assert(out[1]["shape"]==Json::array({0,2}) && out[1]["values"]==Json::array());
    assert(out[2]["shape"]==Json::array() && out[2]["values"]==Json::array({33}));
    assert(out[3]==out[0]);
    const auto& gradients=result["gradients"]["values"];
    assert(gradients[0]["shape"]==Json::array({1,2}) && gradients[0]["values"]==Json::array({9,12}));
    assert(gradients[1]["shape"]==Json::array({1,2}) && gradients[1]["values"]==Json::array({0,0}));
    const auto scalar=Json::parse(R"({
      "nodes":[{"id":"x","op":"input","value":7},
               {"id":"expanded","op":"broadcast_to","shape":[2,2],"inputs":["x"]},
               {"id":"same","op":"broadcast_to","shape":[],"inputs":["x"]},
               {"id":"loss","op":"sum","inputs":["expanded"]}],
      "outputs":["expanded","same","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    const auto s=tensor_graph_request(options,scalar);
    assert(s["outputs"][0]["shape"]==Json::array({2,2}) && s["outputs"][0]["values"]==Json::array({7,7,7,7}));
    assert(s["outputs"][1]["shape"]==Json::array() && s["outputs"][1]["values"]==Json::array({7}));
    assert(s["outputs"][2]["values"]==Json::array({28}));
    assert(s["gradients"]["values"][0]["shape"]==Json::array() && s["gradients"]["values"][0]["values"]==Json::array({4}));
    auto reject=[&](const Json &doc,const char *code,const char *message) {
        bool rejected=false;
        try {(void)tensor_graph_request(options,doc);}
        catch(const internal::Failure &e) {
            assert(e.code==code);assert(string(e.what())==message);rejected=true;
        }
        assert(rejected);
    };
    auto bad=weighted;bad["nodes"][2].erase("shape");
    reject(bad,"tensor-input","broadcast_to requires its exact shape");
    bad=weighted;bad["nodes"][2]["shape"]=2;
    reject(bad,"tensor-input","broadcast_to shape must be an array with at most eight dimensions");
    bad=weighted;bad["nodes"][2]["shape"]=Json::array({2});
    reject(bad,"tensor-graph","Graph broadcast cannot reduce input dimensions");
    bad=weighted;bad["nodes"][2]["shape"]=Json::array({2,3});
    reject(bad,"tensor-graph","shapes cannot broadcast");
    for(const Json &value:{Json(-1),Json(1.5),Json(1048577)}) {
        bad=weighted;bad["nodes"][2]["shape"]=Json::array({value,2});
        reject(bad,"tensor-input","expected a bounded nonnegative integer");
    }
    bad=scalar;bad["nodes"][1]["shape"]=Json::array({1,1,1,1,1,1,1,1,1});
    reject(bad,"tensor-input","broadcast_to shape must be an array with at most eight dimensions");
    bad=scalar;bad["nodes"][1]["inputs"]=Json::array({"x","x"});
    reject(bad,"tensor-input","incorrect graph operation input count");
    const auto oversized=Json::parse(R"({
      "nodes":[{"id":"x","op":"input","value":1},
               {"id":"b","op":"broadcast_to","shape":[1024,1025],"inputs":["x"]}],
      "outputs":["b"]})");
    reject(oversized,"tensor-graph","output exceeds element limit");
}
