// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace cx;
void check(const Json& t,const char* id,Json shape,double v) {
    assert(t["id"]==id && t["dtype"]=="f32" && t["shape"]==shape && t["values"].size()==1);
    assert(std::abs(t["values"][0].get<double>()-v)<1e-5);
}
int main() {
    Options opts;opts.tensor_backend="cpu";
    const auto request=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","value":[[1]]},
                {"id":"gate","op":"input","value":[[1]]},
                {"id":"up","op":"input","value":[[2]]},
                {"id":"down","op":"input","value":[[3]]},
                {"id":"y","op":"gated_feed_forward","inputs":["x","gate","up","down"]},
                {"id":"w","op":"constant","value":[[2]]},
                {"id":"weighted","op":"mul","inputs":["y","w"]},
                {"id":"loss","op":"sum","inputs":["weighted"]}],
       "outputs":["y","loss"],"gradients":{"loss":"loss","wrt":["x","gate","up","down"]}})");
    for(const auto* mode:{"default","swiglu","geglu"}) {
        auto q=request;if(string(mode)!="default")q["nodes"][4]["activation"]=mode;
        const bool ge=string(mode)=="geglu";
        const double a=ge?.5*(1+std::erf(1/std::sqrt(2.))):1/(1+std::exp(-1.));
        const double da=ge?a+std::exp(-.5)/std::sqrt(2*std::acos(-1.)):a+a*(1-a);
        auto r=tensor_graph_request(opts,q);
        const auto shape=Json::array({1,1});
        check(r["outputs"][0],"y",shape,6*a);check(r["outputs"][1],"loss",Json::array(),12*a);
        const auto& g=r["gradients"]["values"];
        check(g[0],"x",shape,12*(a+da));check(g[1],"gate",shape,12*da);
        check(g[2],"up",shape,6*a);check(g[3],"down",shape,4*a);
        q["nodes"][4]["inputs"]=Json::array({"x","gate","gate","down"});
        r=tensor_graph_request(opts,q);
        check(r["outputs"][0],"y",shape,3*a);
        check(r["gradients"]["values"][1],"gate",shape,6*(a+da));
        check(r["gradients"]["values"][2],"up",shape,0);
    }
    auto reject=[&](const Options& opt,const Json& req,const char* code,const char* message) {
        bool caught=false;
        try{(void)tensor_graph_request(opt,req);}
        catch(const internal::Failure& e){if(e.code!=code || string(e.what())!=message)std::cerr<<e.code<<": "<<e.what()<<"; expected "<<message<<"\n";assert(e.code==code && string(e.what())==message);caught=true;}
        assert(caught);
    };
    auto bad=request;bad["nodes"][4]["inputs"].erase(3);reject(opts,bad,"tensor-input","incorrect graph operation input count");
    bad=request;bad["nodes"][4]["activation"]="relu";reject(opts,bad,"tensor-input","gated_feed_forward activation must be swiglu or geglu");
    for(const auto& v:{Json(false),Json(nullptr),Json(2)}){bad=request;bad["nodes"][4]["activation"]=v;reject(opts,bad,"tensor-input","gated_feed_forward activation must be a string");}
    for(const auto* key:{"axis","keepDims","epsilon"}){bad=request;bad["nodes"][4][key]=0;reject(opts,bad,"tensor-input","gated_feed_forward uses final hidden dimension without axis, keepDims or epsilon");}
    bad=request;bad["nodes"][4]["inputs"][3]="future";reject(opts,bad,"tensor-input","unknown or forward graph reference: future");
    bad=request;bad["nodes"][1]["value"]=Json::array({1});reject(opts,bad,"tensor-graph","Invalid gated feed-forward rank");
    bad=request;bad["nodes"][2]["value"]=Json::array({Json::array({1,2})});reject(opts,bad,"tensor-graph","Incompatible gated feed-forward shapes");
    bad=request;bad["nodes"][1].erase("value");bad["nodes"][1]["dtype"]="u8";bad["nodes"][1]["shape"]=Json::array({1,1});bad["nodes"][1]["values"]=Json::array({1});reject(opts,bad,"tensor-graph","Gated feed-forward requires F32");
    bad=request;auto expanded=bad["nodes"][4];bad["nodes"].erase(bad["nodes"].begin()+4,bad["nodes"].end());
    for(int i=0;i<248;++i)bad["nodes"].push_back({{"id","extra"+std::to_string(i)},{"op","constant"},{"value",0}});
    bad["nodes"].push_back(expanded);bad["outputs"]=Json::array({"y"});bad.erase("gradients");
    reject(opts,bad,"tensor-graph","Graph node capacity exceeded");
    bad=request;bad["nodes"].erase(bad["nodes"].begin()+5,bad["nodes"].end());bad["outputs"]=Json::array({"y"});bad.erase("gradients");
    for(int i=0;i<4;++i){
        auto& n=bad["nodes"][i];n.erase("value");const int rows=i==0?1025:i==3?1024:1,cols=i==1||i==2?1024:1;
        n["shape"]=Json::array({rows,cols});n["values"]=std::vector<int>(rows*cols,0);
    }
    reject(opts,bad,"tensor-graph","output exceeds element limit");
    Options ggml=opts;ggml.tensor_backend="ggml";reject(ggml,request,"tensor-backend","gated_feed_forward graph operation requires the CPU backend");
}
