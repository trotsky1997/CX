// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace cx;
void check(const Json& t,const char* id,Json shape,std::initializer_list<double> values) {
    assert(t["id"]==id && t["dtype"]=="f32" && t["shape"]==shape && t["values"].size()==values.size());
    std::size_t i=0;for(double v:values)assert(std::abs(t["values"][i++].get<double>()-v)<1e-5);
}
int main() {
    Options opts;opts.tensor_backend="cpu";
    const auto request=Json::parse(R"({
      "nodes":[{"id":"x","op":"input","value":[[0,0,0],[2,1,-3],[100,-100,-100]]},
               {"id":"ce","op":"cross_entropy","inputs":["x"],"labels":[1,99,0],"ignoredId":99},
               {"id":"seed","op":"constant","value":-3},
               {"id":"weighted","op":"mul","inputs":["ce","seed"]},
               {"id":"loss","op":"add","inputs":["weighted","weighted"]}],
      "outputs":["ce","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    auto r=tensor_graph_request(opts,request);
    check(r["outputs"][0],"ce",Json::array(),{std::log(3.)/2});
    check(r["outputs"][1],"loss",Json::array(),{-3*std::log(3.)});
    check(r["gradients"]["values"][0],"x",Json::array({3,3}),{-1,2,-1,0,0,0,0,0,0});
    auto zero=request;zero["nodes"][1]["labels"]=Json::array({99,99,99});zero["nodes"][1]["emptyPolicy"]="zero";
    r=tensor_graph_request(opts,zero);
    check(r["outputs"][0],"ce",Json::array(),{0});check(r["outputs"][1],"loss",Json::array(),{0});
    check(r["gradients"]["values"][0],"x",Json::array({3,3}),{0,0,0,0,0,0,0,0,0});
    const auto empty=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","shape":[0,3],"values":[]},
                {"id":"loss","op":"cross_entropy","inputs":["x"],"labels":[],"emptyPolicy":"zero"}],
       "outputs":["loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    r=tensor_graph_request(opts,empty);check(r["outputs"][0],"loss",Json::array(),{0});
    check(r["gradients"]["values"][0],"x",Json::array({0,3}),{});
    auto reject=[&](const Options& opt,const Json& req,const char* code,const char* message) {
        bool caught=false;try{(void)tensor_graph_request(opt,req);}
        catch(const internal::Failure& e){if(e.code!=code || string(e.what())!=message)std::cerr<<e.code<<": "<<e.what()<<"; expected "<<message<<"\n";assert(e.code==code && string(e.what())==message);caught=true;}
        assert(caught);
    };
    auto bad=zero;bad["nodes"][1].erase("emptyPolicy");reject(opts,bad,"tensor-graph","Cross entropy has no active labels");
    bad=request;bad["nodes"][1].erase("labels");reject(opts,bad,"tensor-input","cross entropy labels must be a bounded array");
    for(const auto* field:{"labels","ignoredId"})for(const auto& value:{Json(-1),Json(1.5),Json(true),Json(nullptr),Json("2"),Json(1048577)}) {
        bad=request;if(string(field)=="labels")bad["nodes"][1][field][0]=value;else bad["nodes"][1][field]=value;
        reject(opts,bad,"tensor-input","expected a bounded nonnegative integer");
    }
    bad=request;bad["nodes"][1]["labels"]=Json::array({1,99});reject(opts,bad,"tensor-graph","Cross entropy requires [rows, classes] and one label per row");
    bad=request;bad["nodes"][1]["labels"][0]=3;reject(opts,bad,"tensor-graph","Cross entropy label is outside classes");
    bad=request;bad["nodes"][0]["value"]=Json::array({0,1,2});reject(opts,bad,"tensor-graph","Cross entropy requires [rows, classes] and one label per row");
    bad=request;bad["nodes"][0].erase("value");bad["nodes"][0]["dtype"]="u8";bad["nodes"][0]["shape"]=Json::array({3,3});bad["nodes"][0]["values"]=Json::array({0,1,2,3,4,5,6,7,8});
    reject(opts,bad,"tensor-graph","Graph operations require f32");
    bad=request;bad["nodes"][1]["inputs"].push_back("x");reject(opts,bad,"tensor-input","incorrect graph operation input count");
    for(auto value:{Json("ignore"),Json(false),Json(nullptr)}){bad=request;bad["nodes"][1]["emptyPolicy"]=value;reject(opts,bad,"tensor-input","emptyPolicy must be error or zero");}
    for(const auto* field:{"axis","keepDims","epsilon","smoothing"}){bad=request;bad["nodes"][1][field]=0;reject(opts,bad,"tensor-input","cross_entropy uses rank-two logits without axis, keepDims, epsilon or smoothing");}
    const auto invalid_logits=Json::parse(R"({
       "nodes":[{"id":"n","op":"constant","value":[[1,2],[1,0]]},
                {"id":"d","op":"constant","value":[[1,1],[0,0]]},
                {"id":"x","op":"div","inputs":["n","d"]},
                {"id":"loss","op":"cross_entropy","inputs":["x"],"labels":[1,99],"ignoredId":99}],
       "outputs":["loss"]})");
    reject(opts,invalid_logits,"tensor-graph","Cross entropy logits must be finite");
    const auto invalid_seed=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","value":[[0,0]]},
                {"id":"ce","op":"cross_entropy","inputs":["x"],"labels":[1]},
                {"id":"one","op":"constant","value":1},{"id":"zero","op":"constant","value":0},
                {"id":"seed","op":"div","inputs":["one","zero"]},
                {"id":"loss","op":"mul","inputs":["ce","seed"]}],
       "outputs":["loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    reject(opts,invalid_seed,"tensor-graph","Nonfinite upstream cross-entropy gradient");
    bad=request;bad["nodes"][0]["value"]=Json::array({Json::array({3.4e38,-3.4e38,0}),Json::array({0,0,0}),Json::array({-3.4e38,3.4e38,0})});
    reject(opts,bad,"tensor-graph","Cross entropy loss is outside finite f32");
    Options ggml=opts;ggml.tensor_backend="ggml";reject(ggml,request,"tensor-backend","cross_entropy graph operation requires the CPU backend");
}
