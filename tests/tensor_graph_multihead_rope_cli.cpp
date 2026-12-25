// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace cx;
void check(const Json& t,const char* id,Json shape,std::initializer_list<double> values) {
    assert(t["id"]==id && t["dtype"]=="f32" && t["shape"]==shape && t["values"].size()==values.size());
    std::size_t i=0;for(double v:values) assert(std::abs(t["values"][i++].get<double>()-v)<1e-4);
}
int main() {
    Options opts;opts.tensor_backend="cpu";
    const auto request=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","shape":[1,2,2,3],"values":[1,0,8,0,1,9,2,0,10,0,2,11]},
                {"id":"r","op":"multihead_rope","inputs":["x"],"rotaryDimension":2,"positionOffset":1,"theta":4},
                {"id":"identity","op":"multihead_rope","inputs":["x"],"rotaryDimension":0},
                {"id":"seed","op":"constant","shape":[1,2,2,3],"values":[1,2,3,4,5,6,7,8,9,10,11,12]},
                {"id":"weighted","op":"mul","inputs":["r","seed"]},
                {"id":"loss","op":"sum","inputs":["weighted"]}],
       "outputs":["r","identity","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    const auto shape=Json::array({1,2,2,3});const double c1=std::cos(1.),s1=std::sin(1.),c2=std::cos(2.),s2=std::sin(2.);
    auto r=tensor_graph_request(opts,request);
    check(r["outputs"][0],"r",shape,{c1,s1,8,-s2,c2,9,2*c1,2*s1,10,-2*s2,2*c2,11});
    check(r["outputs"][1],"identity",shape,{1,0,8,0,1,9,2,0,10,0,2,11});
    const double loss=c1+2*s1+24-4*s2+5*c2+54+14*c1+16*s1+90-20*s2+22*c2+132;
    check(r["outputs"][2],"loss",Json::array(),{loss});
    check(r["gradients"]["values"][0],"x",shape,{c1+2*s1,-s1+2*c1,3,4*c2+5*s2,-4*s2+5*c2,6,7*c1+8*s1,-7*s1+8*c1,9,10*c2+11*s2,-10*s2+11*c2,12});
    auto default_offset=request;default_offset["nodes"][1].erase("positionOffset");default_offset["nodes"][1].erase("theta");
    r=tensor_graph_request(opts,default_offset);
    check(r["outputs"][0],"r",shape,{1,0,8,-s1,c1,9,2,0,10,-2*s1,2*c1,11});
    const auto empty=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","shape":[2,0,3,2],"values":[]},
                {"id":"r","op":"multihead_rope","inputs":["x"],"rotaryDimension":2},
                {"id":"loss","op":"sum","inputs":["r"]}],
       "outputs":["r","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    r=tensor_graph_request(opts,empty);
    check(r["outputs"][0],"r",Json::array({2,0,3,2}),{});check(r["outputs"][1],"loss",Json::array(),{0});check(r["gradients"]["values"][0],"x",Json::array({2,0,3,2}),{});
    auto reject=[&](const Options& opt,const Json& req,const char* code,const char* message){
        bool caught=false;try{(void)tensor_graph_request(opt,req);}
        catch(const internal::Failure& e){if(e.code!=code || string(e.what())!=message)std::cerr<<e.code<<": "<<e.what()<<"; expected "<<message<<"\n";assert(e.code==code && string(e.what())==message);caught=true;}assert(caught);
    };
    auto bad=request;bad["nodes"][1].erase("rotaryDimension");reject(opts,bad,"tensor-input","multihead_rope requires rotaryDimension");
    for(auto field:{"rotaryDimension","positionOffset"})for(auto v:{Json(-1),Json(1.5),Json(true),Json("2"),Json(nullptr),Json(1048577)}) {
        bad=request;bad["nodes"][1][field]=v;reject(opts,bad,"tensor-input","expected a bounded nonnegative integer");
    }
    for(auto dim:{3,4}){bad=request;bad["nodes"][1]["rotaryDimension"]=dim;reject(opts,bad,"tensor-graph","RoPE rotary width must be even and within features");}
    for(auto value:{Json(0),Json(-1),Json("4"),Json(true),Json(nullptr)}){bad=request;bad["nodes"][1]["theta"]=value;reject(opts,bad,"tensor-input","multihead_rope theta must be a finite positive number");}
    bad=request;bad["nodes"][0]["shape"]=Json::array({2,2,3});reject(opts,bad,"tensor-graph","Multihead RoPE requires [batch,heads,time,features]");
    bad=request;bad["nodes"][0]["dtype"]="u8";reject(opts,bad,"tensor-graph","Multihead RoPE requires F32");
    bad=request;bad["nodes"][1]["inputs"].push_back("x");reject(opts,bad,"tensor-input","incorrect graph operation input count");
    for(auto field:{"axis","keepDims","epsilon"}){bad=request;bad["nodes"][1][field]=0;reject(opts,bad,"tensor-input","multihead_rope uses the final feature and sequence dimensions without axis, keepDims or epsilon");}
    bad=request;bad["nodes"][1]["inputs"][0]="future";reject(opts,bad,"tensor-input","unknown or forward graph reference: future");
    bad=request;auto expanded=bad["nodes"][1];bad["nodes"].erase(bad["nodes"].begin()+1,bad["nodes"].end());
    for(int i=0;i<253;++i)bad["nodes"].push_back({{"id","extra"+std::to_string(i)},{"op","constant"},{"value",0}});
    bad["nodes"].push_back(expanded);bad["outputs"]=Json::array({"r"});bad.erase("gradients");reject(opts,bad,"tensor-graph","Graph node capacity exceeded");
    Options ggml=opts;ggml.tensor_backend="ggml";reject(ggml,request,"tensor-backend","multihead_rope graph operation requires the CPU backend");
}
