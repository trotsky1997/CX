// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
using namespace cx;
int main() {
    Options options;
    options.tensor_backend="cpu";
    const auto weighted=Json::parse(R"({
      "nodes":[{"id":"x","op":"input","value":[[1,2,3],[4,5,6]]},
               {"id":"repeat","op":"repeat_interleave","axis":1,"counts":[2,0,3],"inputs":["x"]},
               {"id":"seed","op":"constant","shape":[2,5],"values":[1,2,3,4,5,6,7,8,9,10]},
               {"id":"weighted","op":"mul","inputs":["repeat","seed"]},
               {"id":"loss","op":"sum","inputs":["weighted"]}],
      "outputs":["repeat","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    const auto result=tensor_graph_request(options,weighted);
    assert(result["backend"]=="cpu");
    const auto& out=result["outputs"];
    assert(out[0]["shape"]==Json::array({2,5}));
    assert(out[0]["values"]==Json::array({1,1,3,3,3,4,4,6,6,6}));
    assert(out[1]["shape"]==Json::array() && out[1]["values"]==Json::array({253}));
    assert(result["gradients"]["values"][0]["shape"]==Json::array({2,3}));
    assert(result["gradients"]["values"][0]["values"]==Json::array({3,0,12,13,0,27}));
    const auto degenerate=Json::parse(R"({
      "nodes":[{"id":"x","op":"input","value":[[1,2,3],[4,5,6]]},
               {"id":"z","op":"input","shape":[0,2],"values":[]},
               {"id":"long","op":"constant","value":[1,2,3,4,5,6,7,8,9]},
               {"id":"allzero","op":"repeat_interleave","axis":1,"counts":[0,0,0],"inputs":["x"]},
               {"id":"empty","op":"repeat_interleave","axis":0,"counts":[],"inputs":["z"]},
               {"id":"same","op":"repeat_interleave","axis":0,"counts":[1,1,1,1,1,1,1,1,1],"inputs":["long"]},
               {"id":"loss","op":"sum","inputs":["allzero"]}],
      "outputs":["allzero","empty","same","loss"],
      "gradients":{"loss":"loss","wrt":["x","z"]}})");
    const auto d=tensor_graph_request(options,degenerate);
    assert(d["outputs"][0]["shape"]==Json::array({2,0}) && d["outputs"][0]["values"]==Json::array());
    assert(d["outputs"][1]["shape"]==Json::array({0,2}) && d["outputs"][1]["values"]==Json::array());
    assert(d["outputs"][2]["shape"]==Json::array({9}));
    assert(d["outputs"][2]["values"]==Json::array({1,2,3,4,5,6,7,8,9}));
    assert(d["outputs"][3]["values"]==Json::array({0}));
    assert(d["gradients"]["values"][0]["values"]==Json::array({0,0,0,0,0,0}));
    assert(d["gradients"]["values"][1]["shape"]==Json::array({0,2}));
    assert(d["gradients"]["values"][1]["values"]==Json::array());
    auto reject=[&](const Json& doc,const char *code,const char *message) {
        bool rejected=false;
        try {(void)tensor_graph_request(options,doc);}
        catch(const internal::Failure &e) {
            assert(e.code==code);assert(string(e.what())==message);rejected=true;
        }
        assert(rejected);
    };
    for(const char *key:{"axis","counts"}) {
        auto bad=weighted;bad["nodes"][1].erase(key);
        reject(bad,"tensor-input","repeat_interleave requires axis and counts");
    }
    auto bad=weighted;bad["nodes"][1]["counts"]=2;
    reject(bad,"tensor-input","counts must be a bounded array");
    bad=weighted;bad["nodes"][1]["counts"]=Json::array({1,2});
    reject(bad,"tensor-graph","Graph repeat counts must match input axis extent");
    bad=weighted;bad["nodes"][1]["axis"]=2;
    reject(bad,"tensor-graph","Graph repeat requires a valid explicit axis");
    for(const Json &invalid:{Json(-1),Json(1.5),Json(1048577)}) {
        bad=weighted;bad["nodes"][1]["counts"]=Json::array({invalid,0,3});
        reject(bad,"tensor-input","expected a bounded nonnegative integer");
    }
    bad=weighted;bad["nodes"][1]["inputs"]=Json::array({"x","x"});
    reject(bad,"tensor-input","incorrect graph operation input count");
    const auto oversized=Json::parse(R"({
      "nodes":[{"id":"x","op":"input","value":[[1,2,3],[4,5,6]]},
               {"id":"repeat","op":"repeat_interleave","axis":1,"counts":[1048576,0,1],"inputs":["x"]}],
      "outputs":["repeat"]})");
    reject(oversized,"tensor-graph","output exceeds element limit");
}
