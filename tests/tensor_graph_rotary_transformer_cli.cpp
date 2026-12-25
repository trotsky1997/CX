// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace cx;
void close(double a,double b,double tolerance=1e-5){if(std::abs(a-b)>=tolerance)std::cerr<<a<<" != "<<b<<"\n";assert(std::abs(a-b)<tolerance);}
int main() {
    Options opts;opts.tensor_backend="cpu";
    const auto request=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","shape":[1,2,2],"values":[1,0,0,1]},
                {"id":"q","op":"input","shape":[2,2],"values":[1,0,0,1]},
                {"id":"k","op":"input","shape":[2,2],"values":[1,0,0,1]},
                {"id":"v","op":"input","shape":[2,2],"values":[1,0,0,1]},
                {"id":"o","op":"input","shape":[2,2],"values":[1,0,0,1]},
                {"id":"an","op":"input","value":[1,1]},
                {"id":"fn","op":"constant","value":[1,1]},
                {"id":"gate","op":"constant","value":[[0],[0]]},
                {"id":"up","op":"constant","value":[[0],[0]]},
                {"id":"down","op":"constant","value":[[0,0]]},
                {"id":"y","op":"transformer_block","inputs":["x","q","k","v","o"],"queryHeads":1,"kvHeads":1,"depth":2,"epsilon":1,"causal":false,"rotaryDimension":2,"positionOffset":1,"theta":10000},
                {"id":"seed","op":"constant","shape":[1,2,2],"values":[1,2,3,4]},
                {"id":"weighted","op":"mul","inputs":["y","seed"]},
                {"id":"loss","op":"sum","inputs":["weighted"]}],
       "outputs":["y","loss"],"gradients":{"loss":"loss","wrt":["x","q","k","v","o","an"]}})");
    const double a=1/std::sqrt(1.5),p=1/(1+std::exp(-a*a*(1+std::sin(1.))/std::sqrt(2.)));
    const double p0=1/(1+std::exp(-a*a/std::sqrt(2.)));
    auto reject=[&](const Options& opt,const Json& req,const char* code,const char* message){
        bool caught=false;try{(void)tensor_graph_request(opt,req);}
        catch(const internal::Failure& e){if(e.code!=code || string(e.what())!=message)std::cerr<<e.code<<": "<<e.what()<<"; expected "<<message<<"\n";assert(e.code==code && string(e.what())==message);caught=true;}assert(caught);
    };
    for(bool gated:{false,true}) {
        auto q=request;auto& n=q["nodes"][10];
        if(gated){n["op"]="gated_transformer_block";for(auto ref:{"an","fn","gate","up","down"})n["inputs"].push_back(ref);}
        auto verify=[&](const Json& r,double prob){
            const auto& y=r["outputs"][0];assert(y["shape"]==Json::array({1,2,2}) && y["dtype"]=="f32");
            const double diagonal=1+a*prob,off=a*(1-prob);
            close(y["values"][0].get<double>(),diagonal);close(y["values"][1].get<double>(),off);
            close(y["values"][2].get<double>(),off);close(y["values"][3].get<double>(),diagonal);
            close(r["outputs"][1]["values"][0].get<double>(),5*(diagonal+off));
        };
        auto r=tensor_graph_request(opts,q);verify(r,p);
        auto id=q;id["nodes"][10]["rotaryDimension"]=0;auto unchanged=tensor_graph_request(opts,id);verify(unchanged,p0);
        auto def=q;def["nodes"][10].erase("rotaryDimension");def["nodes"][10].erase("positionOffset");def["nodes"][10].erase("theta");
        auto without=tensor_graph_request(opts,def);verify(without,p0);
        assert(unchanged["outputs"]==without["outputs"] && unchanged["gradients"]==without["gradients"]);
        assert(std::abs(r["outputs"][0]["values"][0].get<double>()-without["outputs"][0]["values"][0].get<double>())>1e-3);
        const auto& grad=r["gradients"]["values"];
        for(int i=0;i<6;++i) {
            const int count=i==5?2:4;
            for(int j=0;j<count;++j) {
                auto perturb=q;auto& value=perturb["nodes"][i][i==5?"value":"values"][j];
                const double old=value.get<double>(),step=.001;
                value=old+step;double hi=tensor_graph_request(opts,perturb)["outputs"][1]["values"][0].get<double>();
                value=old-step;double lo=tensor_graph_request(opts,perturb)["outputs"][1]["values"][0].get<double>();
                close(grad[i]["values"][j].get<double>(),(hi-lo)/(2*step),.001);
            }
        }
        for(const char* field:{"rotaryDimension","positionOffset"})for(auto value:{Json(-1),Json(1.5),Json(true),Json("2"),Json(nullptr),Json(1048577)}) {
            auto bad=q;bad["nodes"][10][field]=value;reject(opts,bad,"tensor-input","expected a bounded nonnegative integer");
        }
        for(int dim:{1,4}){auto bad=q;bad["nodes"][10]["rotaryDimension"]=dim;reject(opts,bad,"tensor-graph","RoPE rotary width must be even and within features");}
        for(auto value:{Json(-1),Json(0),Json("4"),Json(true),Json(nullptr)}){auto bad=q;bad["nodes"][10]["theta"]=value;reject(opts,bad,"tensor-input","Transformer rotary theta must be a finite positive number");}
        auto bad=q;bad["nodes"][10].erase("rotaryDimension");reject(opts,bad,"tensor-input","Transformer positionOffset and theta require rotaryDimension");
        for(auto field:{"positionOffset","theta"}){bad=def;bad["nodes"][10][field]=1;reject(opts,bad,"tensor-input","Transformer positionOffset and theta require rotaryDimension");}
        const string kind=q["nodes"][10]["op"];
        Options ggml=opts;ggml.tensor_backend="ggml";reject(ggml,q,"tensor-backend",(kind+" graph operation requires the CPU backend").c_str());
    }
}
