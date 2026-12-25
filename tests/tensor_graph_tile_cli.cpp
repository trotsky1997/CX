// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
using namespace cx;
int main() {
    Options options;
    options.tensor_backend="cpu";
    const auto weighted=Json::parse(R"({
      "nodes":[{"id":"x","op":"input","value":[[1,2],[3,4]]},
               {"id":"t","op":"tile","repetitions":[2,3],"inputs":["x"]},
               {"id":"seed","op":"constant","shape":[4,6],
                "values":[1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24]},
               {"id":"weighted","op":"mul","inputs":["t","seed"]},
               {"id":"loss","op":"sum","inputs":["weighted"]}],
      "outputs":["t","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    const auto result=tensor_graph_request(options,weighted);
    assert(result["backend"]=="cpu");
    const auto& out=result["outputs"];
    assert(out[0]["shape"]==Json::array({4,6}));
    assert(out[0]["values"]==Json::array({1,2,1,2,1,2,3,4,3,4,3,4,1,2,1,2,1,2,3,4,3,4,3,4}));
    assert(out[1]["shape"]==Json::array() && out[1]["values"]==Json::array({828}));
    assert(result["gradients"]["values"][0]["shape"]==Json::array({2,2}));
    assert(result["gradients"]["values"][0]["values"]==Json::array({54,60,90,96}));
    const auto degenerate=Json::parse(R"({
      "nodes":[{"id":"x","op":"input","value":[[1,2],[3,4]]},
               {"id":"s","op":"input","value":7},
               {"id":"empty","op":"tile","repetitions":[0,2],"inputs":["x"]},
               {"id":"scalar","op":"tile","repetitions":[],"inputs":["s"]},
               {"id":"zero","op":"sum","inputs":["empty"]},
               {"id":"loss","op":"add","inputs":["zero","scalar"]}],
      "outputs":["empty","scalar","loss"],
      "gradients":{"loss":"loss","wrt":["x","s"]}})");
    const auto z=tensor_graph_request(options,degenerate);
    assert(z["outputs"][0]["shape"]==Json::array({0,4}));
    assert(z["outputs"][0]["values"]==Json::array());
    assert(z["outputs"][1]["shape"]==Json::array() && z["outputs"][1]["values"]==Json::array({7}));
    assert(z["outputs"][2]["values"]==Json::array({7}));
    assert(z["gradients"]["values"][0]["values"]==Json::array({0,0,0,0}));
    assert(z["gradients"]["values"][1]["values"]==Json::array({1}));
    auto reject=[&](const Json &doc,const char *code,const char *message) {
        bool rejected=false;
        try {(void)tensor_graph_request(options,doc);}
        catch(const internal::Failure &e) {
            assert(e.code==code);assert(string(e.what())==message);rejected=true;
        }
        assert(rejected);
    };
    auto bad=weighted;bad["nodes"][1].erase("repetitions");
    reject(bad,"tensor-input","tile requires repetitions");
    bad=weighted;bad["nodes"][1]["repetitions"]=2;
    reject(bad,"tensor-input","repetitions must be an array with at most eight dimensions");
    bad=weighted;bad["nodes"][1]["repetitions"]=Json::array({2});
    reject(bad,"tensor-graph","Graph tile repetitions must match input rank");
    bad=weighted;bad["nodes"][1]["repetitions"]=Json::array({-1,2});
    reject(bad,"tensor-input","expected a bounded nonnegative integer");
    bad=weighted;bad["nodes"][1]["repetitions"]=Json::array({1.5,2});
    reject(bad,"tensor-input","expected a bounded nonnegative integer");
    bad=weighted;bad["nodes"][1]["repetitions"]=Json::array({1048577,1});
    reject(bad,"tensor-input","expected a bounded nonnegative integer");
    bad=weighted;bad["nodes"][1]["inputs"]=Json::array({"x","x"});
    reject(bad,"tensor-input","incorrect graph operation input count");
    // A valid declared repetition can still exceed the public output
    // cap. Use a standalone request so no unrelated seed shape is involved.
    const auto oversized=Json::parse(R"({
      "nodes":[{"id":"x","op":"input","value":[[1,2],[3,4]]},
               {"id":"t","op":"tile","repetitions":[1024,1024],"inputs":["x"]}],
      "outputs":["t"]})");
    reject(oversized,"tensor-graph","output exceeds element limit");
}
