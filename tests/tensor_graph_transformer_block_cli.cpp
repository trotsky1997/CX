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
                {"id":"up","op":"input","value":[[0],[0]]},
                {"id":"down","op":"input","value":[[1,2]]},
                {"id":"mask","op":"input","value":[[0]]},
                {"id":"y","op":"transformer_block","inputs":["x","q","k","v","o"],"queryHeads":2,"kvHeads":1,"depth":1,"epsilon":1.5},
                {"id":"seed","op":"constant","value":[[[1,2]]]},
                {"id":"weighted","op":"mul","inputs":["y","seed"]},
                {"id":"loss","op":"sum","inputs":["weighted"]}],
       "outputs":["y","loss"],"gradients":{"loss":"loss","wrt":["x","q","k","v","o","up","down","mask"]}})");
    for(int mode=0;mode<4;++mode) {
        auto q=request;const bool ff=mode>=2,mask=mode%2;
        if(ff){q["nodes"][8]["inputs"].push_back("up");q["nodes"][8]["inputs"].push_back("down");}
        if(mask)q["nodes"][8]["inputs"].push_back("mask");
        for(const auto* activation:{"default","gelu","silu","tanh","sigmoid"}) {
            if(!ff && string(activation)!="default")continue;
            auto a=q;if(string(activation)!="default")a["nodes"][8]["activation"]=activation;
            if(mask)a["nodes"][8]["causal"]=false;
            const bool sigmoid=string(activation)=="sigmoid";
            const double derivative=string(activation)=="tanh"?1:sigmoid?.25:.5;
            auto r=tensor_graph_request(opts,a);
            check(r["outputs"][0],"y",Json::array({1,1,2}),{sigmoid?3.5:3,sigmoid?5.:4.});
            check(r["outputs"][1],"loss",Json::array(),{sigmoid?13.5:11});
            const auto& g=r["gradients"]["values"];
            check(g[0],"x",Json::array({1,1,2}),{3.25,2});
            check(g[1],"q",Json::array({2,2}),{0,0,0,0});check(g[2],"k",Json::array({2,1}),{0,0});
            check(g[3],"v",Json::array({2,1}),{1.5,3});check(g[4],"o",Json::array({2,2}),{2,4,2,4});
            check(g[5],"up",Json::array({2,1}),{ff?15*derivative/std::sqrt(14.):0,ff?20*derivative/std::sqrt(14.):0});
            check(g[6],"down",Json::array({1,2}),{sigmoid?.5:0,sigmoid?1.:0});
            check(g[7],"mask",Json::array({1,1}),{0});
        }
    }
    auto reject=[&](const Options& opt,const Json& req,const char* code,const char* message){
        bool caught=false;try{(void)tensor_graph_request(opt,req);}
        catch(const internal::Failure& e){if(e.code!=code || string(e.what())!=message)std::cerr<<e.code<<": "<<e.what()<<"; expected "<<message<<"\n";assert(e.code==code && string(e.what())==message);caught=true;}assert(caught);
    };
    auto bad=request;bad["nodes"][8]["inputs"].erase(4);reject(opts,bad,"tensor-input","incorrect graph operation input count");
    bad=request;bad["nodes"][8]["inputs"]=Json::array({"x","q","k","v","o","up","down","mask","mask"});reject(opts,bad,"tensor-input","incorrect graph operation input count");
    bad=request;bad["nodes"][8].erase("depth");reject(opts,bad,"tensor-input","transformer_block requires queryHeads, kvHeads and depth");
    for(auto field:{"queryHeads","kvHeads","depth"}) {
        bad=request;bad["nodes"][8][field]=-1;reject(opts,bad,"tensor-input","expected a bounded nonnegative integer");
        bad=request;bad["nodes"][8][field]=0;reject(opts,bad,"tensor-graph","Invalid grouped attention heads or depth");
    }
    bad=request;bad["nodes"][8]["epsilon"]=0;reject(opts,bad,"tensor-input","epsilon must be positive");
    bad=request;bad["nodes"][8]["causal"]=1;reject(opts,bad,"tensor-input","causal must be a boolean");
    bad=request;bad["nodes"][8]["activation"]="gelu";reject(opts,bad,"tensor-input","transformer_block activation requires feed-forward weights");
    bad=request;bad["nodes"][8]["inputs"].push_back("up");bad["nodes"][8]["inputs"].push_back("down");bad["nodes"][8]["activation"]=1;
    reject(opts,bad,"tensor-input","transformer_block activation must be a string");
    bad["nodes"][8]["activation"]="relu";reject(opts,bad,"tensor-input","transformer_block activation must be sigmoid, silu, gelu or tanh");
    bad=request;bad["nodes"][8]["inputs"][1]="k";reject(opts,bad,"tensor-graph","Transformer weight shape mismatch");
    bad=request;bad["nodes"][8]["inputs"][4]="future";reject(opts,bad,"tensor-input","unknown or forward graph reference: future");
    for(auto field:{"axis","keepDims","causalOffset"}){bad=request;bad["nodes"][8][field]=0;reject(opts,bad,"tensor-input","transformer_block uses RMS pre-norm QKV without axis, keepDims or causalOffset");}
    bad=request;auto expanded=bad["nodes"][8];bad["nodes"].erase(bad["nodes"].begin()+8,bad["nodes"].end());
    for(int i=0;i<240;++i)bad["nodes"].push_back({{"id","extra"+std::to_string(i)},{"op","constant"},{"value",0}});
    bad["nodes"].push_back(expanded);bad["outputs"]=Json::array({"y"});bad.erase("gradients");reject(opts,bad,"tensor-graph","Graph node capacity exceeded");
    Options ggml=opts;ggml.tensor_backend="ggml";reject(ggml,request,"tensor-backend","transformer_block graph operation requires the CPU backend");
}
