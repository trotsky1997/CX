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
       "nodes":[{"id":"x","op":"input","value":[[1]]},
                {"id":"h","op":"input","value":[[2]]},
                {"id":"c","op":"input","value":[[0.8]]},
                {"id":"wi","op":"input","shape":[4,1],"values":[0,0,0,0]},
                {"id":"wh","op":"input","shape":[4,1],"values":[0,0,0,0]},
                {"id":"bi","op":"input","value":[0,0,0.2,0]},
                {"id":"bh","op":"input","value":[0,0,-0.1,0]},
                {"id":"hn","op":"lstm_hidden","inputs":["x","h","c","wi","wh","bi","bh"]},
                {"id":"cn","op":"lstm_cell_state","inputs":["x","h","c","wi","wh","bi","bh"]},
                {"id":"w","op":"add","inputs":["hn","cn"]},
                {"id":"loss","op":"sum","inputs":["w"]}],
       "outputs":["hn","cn","loss"],"gradients":{"loss":"loss","wrt":["x","h","c","wi","wh","bi","bh"]}})");
    for(int mode=0;mode<4;++mode) {
        auto q=request;
        bool input_bias=mode==1||mode==3,recurrent_bias=mode==2||mode==3;
        for(int node:{7,8}) {
            auto& arguments=q["nodes"][node]["inputs"];
            arguments=Json::array({"x","h","c","wi","wh"});
            if(input_bias)arguments.push_back("bi");
            if(recurrent_bias)arguments.push_back("bh");
            if(mode==2)q["nodes"][node]["recurrentBiasOnly"]=true;
            if(mode==1)q["nodes"][node]["recurrentBiasOnly"]=false;
        }
        auto r=tensor_graph_request(opts,q);
        const double candidate=std::tanh((input_bias?.2:0)+(recurrent_bias?-.1:0));
        const double c=.4+.5*candidate,tanh_c=std::tanh(c),h=.5*tanh_c;
        const double dc=1+.5*(1-tanh_c*tanh_c);
        const double df=dc*.8*.25,di=dc*candidate*.25,dg=dc*.5*(1-candidate*candidate),dout=.25*tanh_c;
        check(r["outputs"][0],"hn",Json::array({1,1}),{h});
        check(r["outputs"][1],"cn",Json::array({1,1}),{c});
        check(r["outputs"][2],"loss",Json::array(),{h+c});
        const auto& grad=r["gradients"]["values"];
        check(grad[0],"x",Json::array({1,1}),{0});
        check(grad[1],"h",Json::array({1,1}),{0});
        check(grad[2],"c",Json::array({1,1}),{.5*dc});
        check(grad[3],"wi",Json::array({4,1}),{df,di,dg,dout});
        check(grad[4],"wh",Json::array({4,1}),{2*df,2*di,2*dg,2*dout});
        check(grad[5],"bi",Json::array({4}),{input_bias?df:0,input_bias?di:0,input_bias?dg:0,input_bias?dout:0});
        check(grad[6],"bh",Json::array({4}),{recurrent_bias?df:0,recurrent_bias?di:0,recurrent_bias?dg:0,recurrent_bias?dout:0});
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
    auto bad=request;bad["nodes"][7]["inputs"]=Json::array({"x","h","c","wi"});
    reject(opts,bad,"tensor-input","incorrect graph operation input count");
    bad=request;bad["nodes"][7]["inputs"].push_back("bi");
    reject(opts,bad,"tensor-input","incorrect graph operation input count");
    for(const auto& value:{Json(1),Json("true"),Json(nullptr)}) {
        bad=request;bad["nodes"][7]["recurrentBiasOnly"]=value;
        reject(opts,bad,"tensor-input","recurrentBiasOnly must be a boolean");
    }
    bad=request;bad["nodes"][7]["recurrentBiasOnly"]=true;
    reject(opts,bad,"tensor-input","LSTM recurrent bias only requires six inputs");
    bad["nodes"][7]["inputs"]=Json::array({"x","h","c","wi","wh"});
    reject(opts,bad,"tensor-input","LSTM recurrent bias only requires six inputs");
    bad=request;bad["nodes"][0]["value"]=Json::array({1});
    reject(opts,bad,"tensor-graph","recurrent tensors must have rank two");
    bad=request;bad["nodes"][1]["value"]=Json::array({Json::array({2}),Json::array({3})});
    reject(opts,bad,"tensor-graph","batch and feature dimensions must be positive and batch sizes must match");
    bad=request;bad["nodes"][2]["value"]=Json::array({Json::array({.8,.9})});
    reject(opts,bad,"tensor-graph","LSTM previous cell shape differs");
    bad=request;bad["nodes"][3]["shape"]=Json::array({2,2});
    reject(opts,bad,"tensor-graph","LSTM weight shapes differ");
    bad=request;bad["nodes"][3]["dtype"]="u8";
    reject(opts,bad,"tensor-graph","LSTM operands must have dtype F32");
    bad=request;bad["nodes"][5]["value"]=Json::array({0,0,0});
    reject(opts,bad,"tensor-graph","LSTM bias must have shape [gate_rows]");
    for(int node:{7,8}) {
        const auto kind=request["nodes"][node]["op"].get<string>();
        for(const auto* field:{"axis","keepDims","epsilon"}) {
            bad=request;bad["nodes"][node][field]=0;
            reject(opts,bad,"tensor-input",(kind+" uses [batch,feature] operands without axis, keepDims or epsilon").c_str());
        }
    }
    Options ggml=opts;ggml.tensor_backend="ggml";
    reject(ggml,request,"tensor-backend","lstm_hidden graph operation requires the CPU backend");
    bad=request;bad["nodes"][7]["op"]="lstm_cell_state";
    reject(ggml,bad,"tensor-backend","lstm_cell_state graph operation requires the CPU backend");
}
