// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace cx;
void check(const Json& t,const char* id,Json shape,std::initializer_list<double> values) {
    assert(t["id"]==id && t["dtype"]=="f32" && t["shape"]==shape && t["values"].size()==values.size());
    std::size_t i=0;
    for(double v:values) assert(std::abs(t["values"][i++].get<double>()-v)<1e-5);
}
int main() {
    Options opts;opts.tensor_backend="cpu";
    const auto request=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","value":[[0,0]]},
                {"id":"h","op":"input","value":[[1,2]]},
                {"id":"wi","op":"input","shape":[6,2],"values":[0,0,0,0,0,0,0,0,0,0,0,0]},
                {"id":"wh","op":"input","shape":[6,2],"values":[0,0,0,0,0,0,0,0,0,2,0,0]},
                {"id":"bi","op":"input","value":[0,0,0,1,0,0]},
                {"id":"bh","op":"input","value":[0,0,0,-1,0,0]},
                {"id":"y","op":"gru_cell","inputs":["x","h","wi","wh","bi","bh"]},
                {"id":"seed","op":"constant","value":[[1,0]]},
                {"id":"w","op":"mul","inputs":["y","seed"]},
                {"id":"loss","op":"sum","inputs":["w"]}],
       "outputs":["y","loss"],"gradients":{"loss":"loss","wrt":["x","h","wi","wh","bi","bh"]}})");
    for(int mode=0;mode<4;++mode) {
        auto q=request;
        bool input_bias=mode==1||mode==3, recurrent_bias=mode==2||mode==3;
        auto& arguments=q["nodes"][6]["inputs"];
        arguments=Json::array({"x","h","wi","wh"});
        if(input_bias) arguments.push_back("bi");
        if(recurrent_bias) arguments.push_back("bh");
        if(mode==2) q["nodes"][6]["recurrentBiasOnly"]=true;
        if(mode==1) q["nodes"][6]["recurrentBiasOnly"]=false;
        auto r=tensor_graph_request(opts,q);
        const double reset=1/(1+std::exp(-(input_bias?1.0:0.0)+(recurrent_bias?1.0:0.0)));
        const double n=std::tanh(4*reset);
        const double y=.5+.5*n;
        const double dn=.5*(1-n*n), dz=.25*(1-n), dr=4*dn*reset*(1-reset);
        check(r["outputs"][0],"y",Json::array({1,2}),{y,1});
        check(r["outputs"][1],"loss",Json::array(),{y});
        const auto& grad=r["gradients"]["values"];
        check(grad[0],"x",Json::array({1,2}),{0,0});
        check(grad[1],"h",Json::array({1,2}),{.5,2*reset*dn});
        check(grad[2],"wi",Json::array({6,2}),{0,0,0,0,0,0,0,0,0,0,0,0});
        check(grad[3],"wh",Json::array({6,2}),{dz,2*dz,0,0,0,0,dr,2*dr,.5*dn,2*reset*dn,0,0});
        check(grad[4],"bi",Json::array({6}),{input_bias?dz:0,0,0,input_bias?dr:0,input_bias?dn:0,0});
        check(grad[5],"bh",Json::array({6}),{recurrent_bias?dz:0,0,0,recurrent_bias?dr:0,recurrent_bias?dn:0,0});
    }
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
    auto bad=request;bad["nodes"][6]["inputs"]=Json::array({"x","h","wi"});
    reject(opts,bad,"tensor-input","incorrect graph operation input count");
    bad=request;bad["nodes"][6]["inputs"].push_back("bi");
    reject(opts,bad,"tensor-input","incorrect graph operation input count");
    for(auto value:{Json(1),Json("true"),Json(nullptr)}) {
        bad=request;bad["nodes"][6]["recurrentBiasOnly"]=value;
        reject(opts,bad,"tensor-input","recurrentBiasOnly must be a boolean");
    }
    bad=request;bad["nodes"][6]["recurrentBiasOnly"]=true;
    reject(opts,bad,"tensor-input","GRU recurrent bias only requires five inputs");
    bad["nodes"][6]["inputs"]=Json::array({"x","h","wi","wh"});
    reject(opts,bad,"tensor-input","GRU recurrent bias only requires five inputs");
    bad=request;bad["nodes"][0]["value"]=Json::array({0,0});
    reject(opts,bad,"tensor-graph","recurrent tensors must have rank two");
    bad=request;bad["nodes"][1]["value"]=Json::array({Json::array({1,2}),Json::array({3,4})});
    reject(opts,bad,"tensor-graph","batch and feature dimensions must be positive and batch sizes must match");
    bad=request;bad["nodes"][2]["shape"]=Json::array({4,3});
    reject(opts,bad,"tensor-graph","GRU weight shapes differ");
    bad=request;bad["nodes"][2]["dtype"]="u8";
    reject(opts,bad,"tensor-graph","GRU operands must have dtype F32");
    bad=request;bad["nodes"][4]["value"]=Json::array({0,0,0});
    reject(opts,bad,"tensor-graph","GRU bias must have shape [gate_rows]");
    for(const auto* field:{"axis","keepDims","epsilon"}) {
        bad=request;bad["nodes"][6][field]=0;
        reject(opts,bad,"tensor-input","gru_cell uses [batch,feature] operands without axis, keepDims or epsilon");
    }
    Options ggml=opts;ggml.tensor_backend="ggml";
    reject(ggml,request,"tensor-backend","gru_cell graph operation requires the CPU backend");
}
