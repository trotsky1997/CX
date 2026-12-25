// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace cx;
void check(const Json& t,const char* id,Json shape,std::initializer_list<double> values) {
    assert(t["id"]==id && t["dtype"]=="f32" && t["shape"]==shape && t["values"].size()==values.size());
    std::size_t i=0;
    for(double v:values) assert(std::abs(t["values"][i++].get<double>()-v)<1e-4);
}
int main() {
    Options opts;opts.tensor_backend="cpu";
    const auto request=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","value":[[1,0,2,0,99],[0,3,0,4,88]]},
                {"id":"r","op":"rope","inputs":["x"],"rotaryDimension":4,"positionOffset":1,"theta":4},
                {"id":"id","op":"rope","inputs":["x"],"rotaryDimension":0},
                {"id":"seed","op":"constant","shape":[2,5],"values":[1,2,3,4,5,6,7,8,9,10]},
                {"id":"w","op":"mul","inputs":["r","seed"]},
                {"id":"loss","op":"sum","inputs":["w"]}],
       "outputs":["r","id","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    const double c1=std::cos(1.0),s1=std::sin(1.0),ch=std::cos(.5),sh=std::sin(.5),c2=std::cos(2.0),s2=std::sin(2.0);
    auto r=tensor_graph_request(opts,request);
    check(r["outputs"][0],"r",Json::array({2,5}),{c1,s1,2*ch,2*sh,99,-3*s2,3*c2,-4*s1,4*c1,88});
    check(r["outputs"][1],"id",Json::array({2,5}),{1,0,2,0,99,0,3,0,4,88});
    const double loss=c1+2*s1+6*ch+8*sh+495-18*s2+21*c2-32*s1+36*c1+880;
    check(r["outputs"][2],"loss",Json::array(),{loss});
    check(r["gradients"]["values"][0],"x",Json::array({2,5}),{c1+2*s1,-s1+2*c1,3*ch+4*sh,-3*sh+4*ch,5,
        6*c2+7*s2,-6*s2+7*c2,8*c1+9*s1,-8*s1+9*c1,10});
    const auto batch=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","shape":[2,1,2],"values":[1,0,0,1]},
                {"id":"r","op":"rope","inputs":["x"],"rotaryDimension":2,"positionOffset":1,"theta":1e100},
                {"id":"default","op":"rope","inputs":["x"],"rotaryDimension":2},
                {"id":"loss","op":"sum","inputs":["r"]}],
       "outputs":["r","default","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    auto b=tensor_graph_request(opts,batch);
    check(b["outputs"][0],"r",Json::array({2,1,2}),{c1,s1,-s1,c1});
    check(b["outputs"][1],"default",Json::array({2,1,2}),{1,0,0,1});
    check(b["outputs"][2],"loss",Json::array(),{2*c1});
    check(b["gradients"]["values"][0],"x",Json::array({2,1,2}),{c1+s1,c1-s1,c1+s1,c1-s1});
    auto reject=[&](const Options& opt,const Json& req,const char* code,const char* message) {
        bool caught=false;
        try {(void)tensor_graph_request(opt,req);}
        catch(const internal::Failure& e){
            if(e.code!=code || string(e.what())!=message)
                std::cerr<<"expected "<<code<<": "<<message<<"; got "<<e.code<<": "<<e.what()<<"\n";
            assert(e.code==code && string(e.what())==message);caught=true;
        }
        assert(caught);
    };
    auto bad=request;bad["nodes"][1].erase("rotaryDimension");
    reject(opts,bad,"tensor-input","rope requires rotaryDimension");
    for(const auto* field:{"rotaryDimension","positionOffset"}) {
        for(const auto& value:{Json(-1),Json(1.5),Json(true),Json("2"),Json(nullptr),Json(1048577)}) {
            bad=request;bad["nodes"][1][field]=value;
            reject(opts,bad,"tensor-input","expected a bounded nonnegative integer");
        }
    }
    for(auto dim:{3,6}) {
        bad=request;bad["nodes"][1]["rotaryDimension"]=dim;
        reject(opts,bad,"tensor-graph","RoPE rotary width must be even and within features");
    }
    for(const auto& value:{Json(0),Json(-1),Json("4"),Json(true),Json(nullptr)}) {
        bad=request;bad["nodes"][1]["theta"]=value;
        reject(opts,bad,"tensor-input","rope theta must be a finite positive number");
    }
    bad=request;bad["nodes"][0]["value"]=Json::array({1,0,2,0,99});
    reject(opts,bad,"tensor-graph","RoPE input rank must be two or three");
    bad=request;bad["nodes"][0].erase("value");
    bad["nodes"][0]["shape"]=Json::array({2,5});bad["nodes"][0]["dtype"]="u8";
    bad["nodes"][0]["values"]=Json::array({1,0,2,0,99,0,3,0,4,88});
    reject(opts,bad,"tensor-graph","Graph operations require f32");
    bad=request;bad["nodes"][1]["inputs"]=Json::array({"x","x"});
    reject(opts,bad,"tensor-input","incorrect graph operation input count");
    for(const auto* option:{"axis","keepDims","epsilon"}) {
        bad=request;bad["nodes"][1][option]=0;
        reject(opts,bad,"tensor-input","rope uses the final feature and sequence dimensions without axis, keepDims or epsilon");
    }
    Options ggml=opts;ggml.tensor_backend="ggml";
    reject(ggml,request,"tensor-backend","rope graph operation requires the CPU backend");
}
