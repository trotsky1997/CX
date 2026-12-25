// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
using namespace cx;
void check(const Json& t,const char* id,Json shape,Json values) {
    assert(t["id"]==id && t["dtype"]=="f32" && t["shape"]==shape && t["values"]==values);
}
int main() {
    Options opts;opts.tensor_backend="cpu";
    const auto request=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","value":[[3,1,1],[4,2,-1]]},
                {"id":"rows","op":"top_k_values","inputs":["x"],"count":2},
                {"id":"cols","op":"top_k_values","inputs":["x"],"axis":0,"count":1,"smallest":true},
                {"id":"rw","op":"constant","value":[[10,20],[30,40]]},
                {"id":"cw","op":"constant","value":[[5,6,7]]},
                {"id":"r","op":"mul","inputs":["rows","rw"]},
                {"id":"c","op":"mul","inputs":["cols","cw"]},
                {"id":"rs","op":"sum","inputs":["r"]},
                {"id":"cs","op":"sum","inputs":["c"]},
                {"id":"loss","op":"add","inputs":["rs","cs"]}],
       "outputs":["rows","cols","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    auto report=tensor_graph_request(opts,request);
    check(report["outputs"][0],"rows",Json::array({2,2}),Json::array({3,1,4,2}));
    check(report["outputs"][1],"cols",Json::array({1,3}),Json::array({3,1,-1}));
    check(report["outputs"][2],"loss",Json::array(),Json::array({264}));
    check(report["gradients"]["values"][0],"x",Json::array({2,3}),Json::array({15,26,0,30,40,7}));
    const auto nonfinite=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","dtype":"f32","value":[[3,1,1],[0,2,-1]]},
                {"id":"d","op":"constant","value":[[1,1,1],[0,1,1]]},
                {"id":"v","op":"div","inputs":["x","d"]},
                {"id":"partial","op":"top_k_values","inputs":["v"],"count":2,"smallest":false},
                {"id":"full","op":"top_k_values","inputs":["v"],"count":3},
                {"id":"zero","op":"top_k_values","inputs":["v"],"count":0},
                {"id":"w","op":"constant","value":[[10,20],[30,40]]},
                {"id":"weighted","op":"mul","inputs":["partial","w"]},
                {"id":"loss","op":"sum","inputs":["weighted"]}],
       "outputs":["partial","full","zero","loss"],"gradients":{"loss":"loss","wrt":["v"]}})");
    auto nf=tensor_graph_request(opts,nonfinite);
    check(nf["outputs"][0],"partial",Json::array({2,2}),Json::array({3,1,2,-1}));
    check(nf["outputs"][1],"full",Json::array({2,3}),Json::array({3,1,1,2,-1,nullptr}));
    check(nf["outputs"][2],"zero",Json::array({2,0}),Json::array());
    check(nf["outputs"][3],"loss",Json::array(),Json::array({70}));
    check(nf["gradients"]["values"][0],"v",Json::array({2,3}),Json::array({10,20,0,0,30,40}));
    const auto edges=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","value":[1,2]},
                {"id":"z","op":"top_k_values","inputs":["x"],"count":0},
                {"id":"e","op":"input","shape":[2,0],"values":[]},
                {"id":"ez","op":"top_k_values","inputs":["e"],"count":0},
                {"id":"zs","op":"sum","inputs":["z"]},{"id":"es","op":"sum","inputs":["ez"]},
                {"id":"loss","op":"add","inputs":["zs","es"]}],
       "outputs":["z","ez","loss"],"gradients":{"loss":"loss","wrt":["x","e"]}})");
    auto edge=tensor_graph_request(opts,edges);
    check(edge["outputs"][0],"z",Json::array({0}),Json::array());
    check(edge["outputs"][1],"ez",Json::array({2,0}),Json::array());
    check(edge["outputs"][2],"loss",Json::array(),Json::array({0}));
    check(edge["gradients"]["values"][0],"x",Json::array({2}),Json::array({0,0}));
    check(edge["gradients"]["values"][1],"e",Json::array({2,0}),Json::array());
    auto reject=[&](const Options& opt,const Json& req,const char* code,const char* message) {
        bool caught=false;
        try {(void)tensor_graph_request(opt,req);}
        catch(const internal::Failure& e){assert(e.code==code && string(e.what())==message);caught=true;}
        assert(caught);
    };
    auto bad=request;bad["nodes"][1].erase("count");
    reject(opts,bad,"tensor-input","top_k_values requires count");
    for(const auto& c:{Json(-1),Json(1.5),Json(true),Json("2"),Json(nullptr),Json(1048577)}) {
        bad=request;bad["nodes"][1]["count"]=c;
        reject(opts,bad,"tensor-input","expected a bounded nonnegative integer");
    }
    bad=request;bad["nodes"][1]["count"]=4;
    reject(opts,bad,"tensor-graph","Top-k exceeds the axis extent");
    bad=request;bad["nodes"][1]["axis"]=2;
    reject(opts,bad,"tensor-graph","Top-k axis is outside the tensor rank");
    bad=request;bad["nodes"][1]["axis"]=-1;
    reject(opts,bad,"tensor-input","expected a bounded nonnegative integer");
    bad=request;bad["nodes"][1]["smallest"]="true";
    reject(opts,bad,"tensor-input","smallest must be a boolean");
    bad=request;bad["nodes"][1]["keepDims"]=true;
    reject(opts,bad,"tensor-input","top_k_values does not accept keepDims");
    bad=request;bad["nodes"][1]["descending"]=true;
    reject(opts,bad,"tensor-input","top_k_values uses smallest, not descending");
    bad=request;bad["nodes"][1]["inputs"]=Json::array({"x","x"});
    reject(opts,bad,"tensor-input","incorrect graph operation input count");
    bad=request;bad["nodes"][0]["value"]=3;
    reject(opts,bad,"tensor-graph","Scalar tensor has no valid top-k axis");
    bad=request;bad["nodes"][0]["dtype"]="u8";bad["nodes"][0]["shape"]=Json::array({2,3});
    bad["nodes"][0].erase("value");bad["nodes"][0]["values"]=Json::array({3,1,1,4,2,0});
    reject(opts,bad,"tensor-graph","Graph operations require f32");
    Options ggml=opts;ggml.tensor_backend="ggml";
    reject(ggml,edges,"tensor-backend","top_k_values graph operation requires the CPU backend");
}
