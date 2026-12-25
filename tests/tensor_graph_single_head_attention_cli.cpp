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
       "nodes":[{"id":"q","op":"input","value":[[0]]},
                {"id":"k","op":"input","value":[[[1],[2]]]},
                {"id":"v","op":"input","value":[[3],[7]]},
                {"id":"m","op":"input","value":[[0,0]]},
                {"id":"y","op":"scaled_dot_product_attention","inputs":["q","k","v","m"]},
                {"id":"weight","op":"constant","value":2},
                {"id":"weighted","op":"mul","inputs":["y","weight"]},
                {"id":"loss","op":"sum","inputs":["weighted"]}],
       "outputs":["y","loss"],"gradients":{"loss":"loss","wrt":["q","k","v","m"]}})");
    auto r=tensor_graph_request(opts,request);
    check(r["outputs"][0],"y",Json::array({1,1}),{5});check(r["outputs"][1],"loss",Json::array(),{10});
    check(r["gradients"]["values"][0],"q",Json::array({1,1}),{2});
    check(r["gradients"]["values"][1],"k",Json::array({1,2,1}),{0,0});
    check(r["gradients"]["values"][2],"v",Json::array({2,1}),{1,1});
    check(r["gradients"]["values"][3],"m",Json::array({1,2}),{-2,2});
    auto q=request;q["nodes"][4]["inputs"]=Json::array({"q","k","v"});
    r=tensor_graph_request(opts,q);check(r["outputs"][0],"y",Json::array({1,1}),{5});
    check(r["gradients"]["values"][3],"m",Json::array({1,2}),{0,0});
    q=request;q["nodes"][4]["causal"]=true;
    r=tensor_graph_request(opts,q);check(r["outputs"][0],"y",Json::array({1,1}),{3});
    check(r["gradients"]["values"][2],"v",Json::array({2,1}),{2,0});
    check(r["gradients"]["values"][3],"m",Json::array({1,2}),{0,0});
    q["nodes"][4]["causalOffset"]=1;r=tensor_graph_request(opts,q);check(r["outputs"][0],"y",Json::array({1,1}),{5});
    const auto batched=Json::parse(R"({
       "nodes":[{"id":"q","op":"input","value":[[[0]],[[0]]]},
                {"id":"k","op":"input","value":[[[1],[2]],[[1],[2]]]},
                {"id":"v","op":"input","value":[[[3],[7]],[[2],[6]]]},
                {"id":"m","op":"input","value":[[[0,0]],[[1.0986122886681098,0]]]},
                {"id":"y","op":"scaled_dot_product_attention","inputs":["q","k","v","m"]},
                {"id":"loss","op":"sum","inputs":["y"]}],
       "outputs":["y","loss"],"gradients":{"loss":"loss","wrt":["q","k","v","m"]}})");
    r=tensor_graph_request(opts,batched);
    check(r["outputs"][0],"y",Json::array({2,1,1}),{5,3});check(r["outputs"][1],"loss",Json::array(),{8});
    check(r["gradients"]["values"][0],"q",Json::array({2,1,1}),{1,.75});
    check(r["gradients"]["values"][1],"k",Json::array({2,2,1}),{0,0,0,0});
    check(r["gradients"]["values"][2],"v",Json::array({2,2,1}),{.5,.5,.75,.25});
    check(r["gradients"]["values"][3],"m",Json::array({2,1,2}),{-1,1,-.75,.75});
    const auto hard=Json::parse(R"({
       "nodes":[{"id":"q","op":"input","value":[[0],[0]]},
                {"id":"k","op":"input","value":[[1],[2]]},
                {"id":"v","op":"input","value":[[3],[7]]},
                {"id":"n","op":"constant","value":[[0,-1],[-1,-1]]},
                {"id":"d","op":"constant","value":[[1,0],[0,0]]},
                {"id":"m","op":"div","inputs":["n","d"]},
                {"id":"y","op":"scaled_dot_product_attention","inputs":["q","k","v","m"]},
                {"id":"loss","op":"sum","inputs":["y"]}],
       "outputs":["y","loss"],"gradients":{"loss":"loss","wrt":["q","k","v","m"]}})");
    r=tensor_graph_request(opts,hard);
    check(r["outputs"][0],"y",Json::array({2,1}),{3,0});check(r["outputs"][1],"loss",Json::array(),{3});
    check(r["gradients"]["values"][0],"q",Json::array({2,1}),{0,0});
    check(r["gradients"]["values"][1],"k",Json::array({2,1}),{0,0});
    check(r["gradients"]["values"][2],"v",Json::array({2,1}),{1,0});
    check(r["gradients"]["values"][3],"m",Json::array({2,2}),{0,0,0,0});
    auto reject=[&](const Options& opt,const Json& req,const char* code,const char* message){
        bool caught=false;try{(void)tensor_graph_request(opt,req);}
        catch(const internal::Failure& e){if(e.code!=code || string(e.what())!=message)std::cerr<<e.code<<": "<<e.what()<<"; expected "<<message<<"\n";assert(e.code==code && string(e.what())==message);caught=true;}assert(caught);
    };
    auto bad=request;bad["nodes"][4]["inputs"]=Json::array({"q","k"});reject(opts,bad,"tensor-input","incorrect graph operation input count");
    bad=request;bad["nodes"][4]["inputs"].push_back("m");reject(opts,bad,"tensor-input","incorrect graph operation input count");
    bad=request;bad["nodes"][4]["causal"]=1;reject(opts,bad,"tensor-input","causal must be a boolean");
    bad=request;bad["nodes"][4]["causalOffset"]=-1;reject(opts,bad,"tensor-input","expected a bounded nonnegative integer");
    for(const auto* field:{"axis","keepDims","epsilon"}){bad=request;bad["nodes"][4][field]=0;reject(opts,bad,"tensor-input","scaled_dot_product_attention uses rank-two or rank-three QKV without axis, keepDims or epsilon");}
    bad=request;bad["nodes"][0]["value"]=Json::array({0});reject(opts,bad,"tensor-graph","Attention input rank must be two or three");
    bad=request;bad["nodes"][2]["value"]=Json::array({Json::array({3})});reject(opts,bad,"tensor-graph","Attention batch, query/key features, or key/value sequence lengths differ");
    bad=request;bad["nodes"][3]["value"]=Json::array({Json::array({0,0,0})});reject(opts,bad,"tensor-graph","Attention mask does not broadcast to [batch, query, key]");
    bad=request;bad["nodes"][3].erase("value");bad["nodes"][3]["dtype"]="u8";bad["nodes"][3]["shape"]=Json::array({1,2});bad["nodes"][3]["values"]=Json::array({0,0});
    reject(opts,bad,"tensor-graph","Attention mask requires F32");
    bad=request;auto expanded=bad["nodes"][4];bad["nodes"].erase(bad["nodes"].begin()+4,bad["nodes"].end());
    for(int i=0;i<248;++i)bad["nodes"].push_back({{"id","extra"+std::to_string(i)},{"op","constant"},{"value",0}});
    bad["nodes"].push_back(expanded);bad["outputs"]=Json::array({"y"});bad.erase("gradients");
    reject(opts,bad,"tensor-graph","Graph node capacity exceeded");
    Options ggml=opts;ggml.tensor_backend="ggml";reject(ggml,request,"tensor-backend","scaled_dot_product_attention graph operation requires the CPU backend");
}
