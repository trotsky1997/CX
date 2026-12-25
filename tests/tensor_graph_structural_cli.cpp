// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
using namespace cx;
int main() {
    Options options;
    options.tensor_backend="cpu";
    const Json main=Json::parse(R"({
      "nodes":[{"id":"x","op":"input","value":[1,2]},
               {"id":"y","op":"input","value":[3,4]},
               {"id":"cat","op":"concatenate","axis":0,"inputs":["x","y","x"]},
               {"id":"stacked","op":"stack","axis":1,"inputs":["x","y","x"]},
               {"id":"padded","op":"pad","paddingBefore":[1],"paddingAfter":[2],"paddingValue":-5,"inputs":["x"]},
               {"id":"a","op":"sum","inputs":["cat"]},
               {"id":"b","op":"sum","inputs":["stacked"]},
               {"id":"c","op":"sum","inputs":["padded"]},
               {"id":"ab","op":"add","inputs":["a","b"]},
               {"id":"loss","op":"add","inputs":["ab","c"]}],
      "outputs":["cat","stacked","padded","loss"],
      "gradients":{"loss":"loss","wrt":["x","y","x"]}})");
    const auto result=tensor_graph_request(options,main);
    assert(result["backend"]=="cpu");
    const auto& out=result["outputs"];
    assert(out[0]["shape"]==Json::array({6}) && out[0]["values"]==Json::array({1,2,3,4,1,2}));
    assert(out[1]["shape"]==Json::array({2,3}) && out[1]["values"]==Json::array({1,3,1,2,4,2}));
    assert(out[2]["shape"]==Json::array({5}) && out[2]["values"]==Json::array({-5,1,2,-5,-5}));
    assert(out[3]["shape"]==Json::array() && out[3]["values"]==Json::array({14}));
    const auto& gradients=result["gradients"]["values"];
    assert(gradients[0]["values"]==Json::array({5,5}));
    assert(gradients[1]["values"]==Json::array({2,2}));
    assert(gradients[2]==gradients[0]);
    const auto degenerate=Json::parse(R"({
      "nodes":[{"id":"x","op":"input","value":[1,2]},
               {"id":"c","op":"constant","value":7},
               {"id":"empty","op":"input","shape":[0,2],"values":[]},
               {"id":"single","op":"concatenate","axis":0,"inputs":["x"]},
               {"id":"one","op":"stack","axis":0,"inputs":["c"]},
               {"id":"scalar","op":"pad","paddingBefore":[],"paddingAfter":[],"inputs":["c"]},
               {"id":"fill","op":"pad","paddingBefore":[1,0],"paddingAfter":[0,0],"inputs":["empty"]}],
      "outputs":["single","one","scalar","fill"]})");
    const auto got=tensor_graph_request(options,degenerate);
    const auto& shapes=got["outputs"];
    assert(shapes[0]["shape"]==Json::array({2}) && shapes[0]["values"]==Json::array({1,2}));
    assert(shapes[1]["shape"]==Json::array({1}) && shapes[1]["values"]==Json::array({7}));
    assert(shapes[2]["shape"]==Json::array() && shapes[2]["values"]==Json::array({7}));
    assert(shapes[3]["shape"]==Json::array({1,2}) && shapes[3]["values"]==Json::array({0,0}));
    auto reject=[&](const Json &doc,const char *code,const char *message) {
        bool rejected=false;
        try {(void)tensor_graph_request(options,doc);}
        catch(const internal::Failure &err) {
            assert(err.code==code); assert(string(err.what())==message); rejected=true;
        }
        assert(rejected);
    };
    auto bad=main;bad["nodes"][2]["inputs"]=Json::array();
    reject(bad,"tensor-input","incorrect graph operation input count");
    bad=main;bad["nodes"][2].erase("axis");
    reject(bad,"tensor-graph","Graph concatenate requires an explicit valid axis");
    bad=main;bad["nodes"][3]["axis"]=2;
    reject(bad,"tensor-graph","Graph stack requires an explicit insertion axis");
    bad=main;bad["nodes"][4].erase("paddingAfter");
    reject(bad,"tensor-input","pad requires paddingBefore and paddingAfter");
    bad=main;bad["nodes"][4]["paddingBefore"]=Json::array({1,0});
    reject(bad,"tensor-graph","Graph padding dimensions differ from input rank");
    bad=main;bad["nodes"][4]["paddingValue"]="fill";
    reject(bad,"tensor-input","tensor elements must be numbers");
    bad=main;bad["nodes"][4]["paddingBefore"]=Json::array({-1});
    reject(bad,"tensor-input","expected a bounded nonnegative integer");
}
