// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace cx;
void check(const Json& t,const char* id,Json shape,std::initializer_list<double> values) {
    assert(t["id"]==id && t["dtype"]=="f32" && t["shape"]==shape && t["values"].size()==values.size());
    std::size_t i=0;for(double v:values)assert(t["values"][i++].get<double>()==v);
}
int main() {
    Options opts;opts.tensor_backend="cpu";
    const auto request=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","shape":[1,2,4],"values":[1,2,3,4,5,6,7,8]},
                {"id":"s","op":"split_attention_heads","inputs":["x"],"heads":2},
                {"id":"m","op":"merge_attention_heads","inputs":["s"]},
                {"id":"seed","op":"constant","shape":[1,2,2,2],"values":[1,2,3,4,5,6,7,8]},
                {"id":"weighted","op":"mul","inputs":["s","seed"]},
                {"id":"loss","op":"sum","inputs":["weighted"]}],
       "outputs":["s","m","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    auto r=tensor_graph_request(opts,request);
    check(r["outputs"][0],"s",Json::array({1,2,2,2}),{1,2,5,6,3,4,7,8});
    check(r["outputs"][1],"m",Json::array({1,2,4}),{1,2,3,4,5,6,7,8});
    check(r["outputs"][2],"loss",Json::array(),{196});
    check(r["gradients"]["values"][0],"x",Json::array({1,2,4}),{1,2,5,6,3,4,7,8});
    const auto merge=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","shape":[1,2,2,2],"values":[1,2,3,4,5,6,7,8]},
                {"id":"m","op":"merge_attention_heads","inputs":["x"]},
                {"id":"seed","op":"constant","shape":[1,2,4],"values":[1,2,3,4,5,6,7,8]},
                {"id":"weighted","op":"mul","inputs":["m","seed"]},
                {"id":"loss","op":"sum","inputs":["weighted"]}],
       "outputs":["m","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    r=tensor_graph_request(opts,merge);
    check(r["outputs"][0],"m",Json::array({1,2,4}),{1,2,5,6,3,4,7,8});
    check(r["outputs"][1],"loss",Json::array(),{196});
    check(r["gradients"]["values"][0],"x",Json::array({1,2,2,2}),{1,2,5,6,3,4,7,8});
    const auto empty=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","shape":[2,0,4],"values":[]},
                {"id":"s","op":"split_attention_heads","inputs":["x"],"heads":2},
                {"id":"m","op":"merge_attention_heads","inputs":["s"]},
                {"id":"loss","op":"sum","inputs":["m"]}],
       "outputs":["s","m","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    r=tensor_graph_request(opts,empty);
    check(r["outputs"][0],"s",Json::array({2,2,0,2}),{});check(r["outputs"][1],"m",Json::array({2,0,4}),{});check(r["outputs"][2],"loss",Json::array(),{0});
    check(r["gradients"]["values"][0],"x",Json::array({2,0,4}),{});
    auto reject=[&](const Options& opt,const Json& req,const char* code,const char* message){
        bool caught=false;try{(void)tensor_graph_request(opt,req);}
        catch(const internal::Failure& e){if(e.code!=code || string(e.what())!=message)std::cerr<<e.code<<": "<<e.what()<<"; expected "<<message<<"\n";assert(e.code==code && string(e.what())==message);caught=true;}assert(caught);
    };
    auto bad=request;bad["nodes"][1].erase("heads");reject(opts,bad,"tensor-input","split_attention_heads requires heads");
    for(auto v:{Json(-1),Json(1.5),Json(true),Json("2"),Json(nullptr),Json(1048577)}) {
        bad=request;bad["nodes"][1]["heads"]=v;reject(opts,bad,"tensor-input","expected a bounded nonnegative integer");
    }
    bad=request;bad["nodes"][1]["heads"]=0;reject(opts,bad,"tensor-input","heads must be positive");
    bad=request;bad["nodes"][1]["heads"]=3;reject(opts,bad,"tensor-graph","Attention projection requires [batch,time,heads*depth] and positive divisible heads");
    bad=request;bad["nodes"][0]["shape"]=Json::array({2,4});reject(opts,bad,"tensor-graph","Attention projection requires [batch,time,heads*depth] and positive divisible heads");
    bad=merge;bad["nodes"][1]["heads"]=2;reject(opts,bad,"tensor-input","merge_attention_heads infers heads from input shape");
    bad=merge;bad["nodes"][0]["shape"]=Json::array({1,2,4});reject(opts,bad,"tensor-graph","Attention heads require [batch,heads,time,depth] with positive heads and depth");
    bad=merge;bad["nodes"][0]["dtype"]="u8";reject(opts,bad,"tensor-graph","Attention heads require F32");
    bad=request;bad["nodes"][0]["dtype"]="u8";reject(opts,bad,"tensor-graph","Attention projection requires F32");
    for(const auto& req:{request,merge}) {
        const auto kind=req["nodes"][1]["op"].get<string>();
        bad=req;bad["nodes"][1]["inputs"].push_back("x");reject(opts,bad,"tensor-input","incorrect graph operation input count");
        for(auto field:{"axis","keepDims","epsilon"}){bad=req;bad["nodes"][1][field]=0;reject(opts,bad,"tensor-input",(kind+" uses transformer projection layout without axis, keepDims or epsilon").c_str());}
        bad=req;bad["nodes"][1]["inputs"][0]="future";reject(opts,bad,"tensor-input","unknown or forward graph reference: future");
        Options ggml=opts;ggml.tensor_backend="ggml";reject(ggml,req,"tensor-backend",(kind+" graph operation requires the CPU backend").c_str());
        bad=req;auto expanded=bad["nodes"][1];bad["nodes"].erase(bad["nodes"].begin()+1,bad["nodes"].end());
        for(int i=0;i<254;++i)bad["nodes"].push_back({{"id","extra"+std::to_string(i)},{"op","constant"},{"value",0}});
        bad["nodes"].push_back(expanded);bad["outputs"]=Json::array({expanded["id"]});bad.erase("gradients");
        reject(opts,bad,"tensor-graph","Graph node capacity exceeded");
    }
}
