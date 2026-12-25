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
       "nodes":[{"id":"x","op":"input","value":[[[1,2]]]},
                {"id":"q","op":"input","value":[[0,0],[0,0]]},
                {"id":"k","op":"input","value":[[0],[0]]},
                {"id":"v","op":"input","value":[[2],[1]]},
                {"id":"o","op":"input","value":[[1,0],[0,1]]},
                {"id":"an","op":"input","value":[1,1]},
                {"id":"fn","op":"input","value":[1,1]},
                {"id":"gate","op":"input","value":[[0],[0]]},
                {"id":"up","op":"input","value":[[1],[0]]},
                {"id":"down","op":"input","value":[[1,2]]},
                {"id":"mask","op":"input","value":[[0]]},
                {"id":"y","op":"gated_transformer_block","inputs":["x","q","k","v","o","an","fn","gate","up","down"],"queryHeads":2,"kvHeads":1,"depth":1,"epsilon":1.5},
                {"id":"seed","op":"constant","value":[[[1,2]]]},
                {"id":"weighted","op":"mul","inputs":["y","seed"]},
                {"id":"loss","op":"sum","inputs":["weighted"]}],
       "outputs":["y","loss"],"gradients":{"loss":"loss","wrt":["x","q","k","v","o","an","fn","gate","up","down","mask"]}})");
    for(const auto* activation:{"default","swiglu","geglu"})for(bool mask:{false,true}) {
        auto q=request;if(string(activation)!="default")q["nodes"][11]["activation"]=activation;
        if(mask){q["nodes"][11]["inputs"].push_back("mask");q["nodes"][11]["causal"]=false;}
        auto r=tensor_graph_request(opts,q);
        check(r["outputs"][0],"y",Json::array({1,1,2}),{3,4});check(r["outputs"][1],"loss",Json::array(),{11});
        const auto& g=r["gradients"]["values"];
        check(g[0],"x",Json::array({1,1,2}),{3.25,2});
        check(g[1],"q",Json::array({2,2}),{0,0,0,0});check(g[2],"k",Json::array({2,1}),{0,0});
        check(g[3],"v",Json::array({2,1}),{1.5,3});check(g[4],"o",Json::array({2,2}),{2,4,2,4});
        check(g[5],"an",Json::array({2}),{3,3});check(g[6],"fn",Json::array({2}),{0,0});
        check(g[7],"gate",Json::array({2,1}),{22.5/14,30./14});check(g[8],"up",Json::array({2,1}),{0,0});
        check(g[9],"down",Json::array({1,2}),{0,0});check(g[10],"mask",Json::array({1,1}),{0});
        // Nonzero gate and up produce a genuine activated residual.
        q["nodes"][7]["value"][0][0]=std::sqrt(14.)/3;q["nodes"][8]["value"][0][0]=std::sqrt(14.)/3;
        r=tensor_graph_request(opts,q);
        const bool ge=string(activation)=="geglu";
        const double a=ge?.5*(1+std::erf(1/std::sqrt(2.))):1/(1+std::exp(-1.));
        const double da=ge?a+std::exp(-.5)/std::sqrt(2*std::acos(-1.)):a+a*(1-a);
        check(r["outputs"][0],"y",Json::array({1,1,2}),{3+a,4+2*a});check(r["outputs"][1],"loss",Json::array(),{11+5*a});
        check(r["gradients"]["values"][6],"fn",Json::array({2}),{5*(a+da),0});
        check(r["gradients"]["values"][7],"gate",Json::array({2,1}),{15*da/std::sqrt(14.),20*da/std::sqrt(14.)});
        check(r["gradients"]["values"][8],"up",Json::array({2,1}),{15*a/std::sqrt(14.),20*a/std::sqrt(14.)});
        check(r["gradients"]["values"][9],"down",Json::array({1,2}),{a,2*a});
        const auto an=r["gradients"]["values"][5]["values"][0].get<double>();
        const auto an1=r["gradients"]["values"][5]["values"][1].get<double>();
        q["nodes"][11]["inputs"][6]="an"; // tied normalization ownership/accumulation.
        r=tensor_graph_request(opts,q);
        check(r["gradients"]["values"][5],"an",Json::array({2}),{an+5*(a+da),an1});
        check(r["gradients"]["values"][6],"fn",Json::array({2}),{0,0});
    }
    auto reject=[&](const Options& opt,const Json& req,const char* code,const char* message){
        bool caught=false;try{(void)tensor_graph_request(opt,req);}
        catch(const internal::Failure& e){if(e.code!=code || string(e.what())!=message)std::cerr<<e.code<<": "<<e.what()<<"; expected "<<message<<"\n";assert(e.code==code && string(e.what())==message);caught=true;}assert(caught);
    };
    auto bad=request;bad["nodes"][11]["inputs"].erase(9);reject(opts,bad,"tensor-input","incorrect graph operation input count");
    bad=request;bad["nodes"][11]["inputs"].push_back("mask");bad["nodes"][11]["inputs"].push_back("mask");reject(opts,bad,"tensor-input","incorrect graph operation input count");
    bad=request;bad["nodes"][11].erase("depth");reject(opts,bad,"tensor-input","gated_transformer_block requires queryHeads, kvHeads and depth");
    for(auto field:{"queryHeads","kvHeads","depth"}) {
        bad=request;bad["nodes"][11][field]=-1;reject(opts,bad,"tensor-input","expected a bounded nonnegative integer");
        bad=request;bad["nodes"][11][field]=0;reject(opts,bad,"tensor-graph","Invalid grouped attention heads or depth");
    }
    bad=request;bad["nodes"][11]["epsilon"]=0;reject(opts,bad,"tensor-input","epsilon must be positive");
    bad=request;bad["nodes"][11]["causal"]=1;reject(opts,bad,"tensor-input","causal must be a boolean");
    bad=request;bad["nodes"][11]["activation"]=1;reject(opts,bad,"tensor-input","gated_transformer_block activation must be a string");
    bad=request;bad["nodes"][11]["activation"]="relu";reject(opts,bad,"tensor-input","gated_transformer_block activation must be swiglu or geglu");
    bad=request;bad["nodes"][11]["inputs"][5]="q";reject(opts,bad,"tensor-graph","Gated Transformer normalization scale shape differs");
    bad=request;bad["nodes"][11]["inputs"][9]="q";reject(opts,bad,"tensor-graph","Gated Transformer feed-forward weight shape differs");
    bad=request;bad["nodes"][11]["inputs"][1]="k";reject(opts,bad,"tensor-graph","Transformer weight shape mismatch");
    bad=request;bad["nodes"][11]["inputs"][4]="future";reject(opts,bad,"tensor-input","unknown or forward graph reference: future");
    for(auto field:{"axis","keepDims","causalOffset"}){bad=request;bad["nodes"][11][field]=0;reject(opts,bad,"tensor-input","gated_transformer_block uses learned RMS pre-norm QKV without axis, keepDims or causalOffset");}
    bad=request;auto expanded=bad["nodes"][11];bad["nodes"].erase(bad["nodes"].begin()+11,bad["nodes"].end());
    for(int i=0;i<237;++i)bad["nodes"].push_back({{"id","extra"+std::to_string(i)},{"op","constant"},{"value",0}});
    bad["nodes"].push_back(expanded);bad["outputs"]=Json::array({"y"});bad.erase("gradients");reject(opts,bad,"tensor-graph","Graph node capacity exceeded");
    Options ggml=opts;ggml.tensor_backend="ggml";reject(ggml,request,"tensor-backend","gated_transformer_block graph operation requires the CPU backend");
}
