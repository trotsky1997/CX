// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
#include <cmath>
using namespace cx;
void check(const Json& t,const char* id,Json shape,Json values) {
    assert(t["id"]==id && t["dtype"]=="f32" && t["shape"]==shape && t["values"]==values);
}
int main() {
    Options opts;opts.tensor_backend="cpu";
    const auto request=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","value":[[3,1,1],[4,2,-1]]},
                {"id":"rows","op":"sort_values","inputs":["x"]},
                {"id":"cols","op":"sort_values","inputs":["x"],"axis":0,"descending":true},
                {"id":"w","op":"constant","value":[[10,20,30],[40,50,60]]},
                {"id":"r","op":"mul","inputs":["rows","w"]},
                {"id":"c","op":"mul","inputs":["cols","w"]},
                {"id":"rs","op":"sum","inputs":["r"]},
                {"id":"cs","op":"sum","inputs":["c"]},
                {"id":"loss","op":"add","inputs":["rs","cs"]}],
       "outputs":["rows","cols","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    auto report=tensor_graph_request(opts,request);
    check(report["outputs"][0],"rows",Json::array({2,3}),Json::array({1,1,3,-1,2,4}));
    check(report["outputs"][1],"cols",Json::array({2,3}),Json::array({4,2,1,3,1,-1}));
    check(report["outputs"][2],"loss",Json::array(),Json::array({640}));
    check(report["gradients"]["values"][0],"x",Json::array({2,3}),Json::array({70,60,50,70,70,100}));
    const auto nonfinite=Json::parse(R"({
      "nodes":[{"id":"x","op":"input","dtype":"f32","value":[[3,1,1],[0,2,-1]]},
               {"id":"d","op":"constant","value":[[1,1,1],[0,1,1]]},
               {"id":"v","op":"div","inputs":["x","d"]},
               {"id":"s","op":"sort_values","inputs":["v"],"axis":1,"descending":false},
               {"id":"w","op":"constant","value":[[10,20,30],[40,50,60]]},
               {"id":"weighted","op":"mul","inputs":["s","w"]},
               {"id":"loss","op":"sum","inputs":["weighted"]}],
      "outputs":["s","loss"],"gradients":{"loss":"loss","wrt":["v"]}})");
    auto nf=tensor_graph_request(opts,nonfinite);
    check(nf["outputs"][0],"s",Json::array({2,3}),Json::array({1,1,3,-1,2,nullptr}));
    check(nf["outputs"][1],"loss",Json::array(),Json::array({nullptr}));
    check(nf["gradients"]["values"][0],"v",Json::array({2,3}),Json::array({30,10,20,60,50,40}));
    const auto edges=Json::parse(R"({
      "nodes":[{"id":"z","op":"input","value":[0.0,-0.0,-1,2]},
               {"id":"s","op":"sort_values","inputs":["z"]},
               {"id":"e","op":"input","shape":[2,0],"values":[]},
               {"id":"es","op":"sort_values","inputs":["e"],"descending":true},
               {"id":"loss","op":"sum","inputs":["s"]}],
      "outputs":["s","es"],"gradients":{"loss":"loss","wrt":["e"]}})");
    auto edge=tensor_graph_request(opts,edges);
    check(edge["outputs"][0],"s",Json::array({4}),Json::array({-1,0,0,2}));
    assert(!std::signbit(edge["outputs"][0]["values"][1].get<double>()));
    assert(std::signbit(edge["outputs"][0]["values"][2].get<double>()));
    check(edge["outputs"][1],"es",Json::array({2,0}),Json::array());
    check(edge["gradients"]["values"][0],"e",Json::array({2,0}),Json::array());
    auto reject=[&](const Options& opt,const Json& req,const char* code,const char* message) {
        bool caught=false;
        try {(void)tensor_graph_request(opt,req);}
        catch(const internal::Failure& e){assert(e.code==code && string(e.what())==message);caught=true;}
        assert(caught);
    };
    auto bad=request;bad["nodes"][1]["axis"]=2;
    reject(opts,bad,"tensor-graph","Sort axis is outside the tensor rank");
    bad=request;bad["nodes"][1]["axis"]=-1;
    reject(opts,bad,"tensor-input","expected a bounded nonnegative integer");
    bad=request;bad["nodes"][1]["descending"]="true";
    reject(opts,bad,"tensor-input","descending must be a boolean");
    bad=request;bad["nodes"][1]["keepDims"]=true;
    reject(opts,bad,"tensor-input","sort_values does not accept keepDims");
    bad=request;bad["nodes"][1]["inputs"]=Json::array({"x","x"});
    reject(opts,bad,"tensor-input","incorrect graph operation input count");
    bad=request;bad["nodes"][0]["value"]=3;
    reject(opts,bad,"tensor-graph","Scalar tensor has no valid sort axis");
    bad=request;bad["nodes"][0]["dtype"]="u8";bad["nodes"][0]["shape"]=Json::array({2,3});
    bad["nodes"][0].erase("value");bad["nodes"][0]["values"]=Json::array({3,1,1,4,2,0});
    reject(opts,bad,"tensor-graph","Graph operations require f32");
    Options ggml=opts;ggml.tensor_backend="ggml";
    reject(ggml,edges,"tensor-backend","sort_values graph operation requires the CPU backend");
}
