// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace cx;
void check(const Json& t,const char* id,Json shape,std::initializer_list<double> values) {
    assert(t["id"]==id && t["dtype"]=="f32" && t["shape"]==shape && t["values"].size()==values.size());
    std::size_t i=0;for(double v:values) assert(std::abs(t["values"][i++].get<double>()-v)<1e-5);
}
int main() {
    Options opts;opts.tensor_backend="cpu";
    const auto layer=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","value":[[1,3],[3,5]]},
                {"id":"scale","op":"input","value":[2,4]},
                {"id":"bias","op":"input","value":[1,-1]},
                {"id":"y","op":"layer_norm_affine","inputs":["x","scale","bias"],"axis":0,"epsilon":3},
                {"id":"w","op":"input","value":[[1,2],[3,4]]},
                {"id":"weighted","op":"mul","inputs":["y","w"]},
                {"id":"loss","op":"sum","inputs":["weighted"]}],
       "outputs":["y","loss"],"gradients":{"loss":"loss","wrt":["x","scale","bias"]}})");
    auto r=tensor_graph_request(opts,layer);
    check(r["outputs"][0],"y",Json::array({2,2}),{0,0,1,1});
    check(r["outputs"][1],"loss",Json::array(),{7});
    check(r["gradients"]["values"][0],"x",Json::array({2,2}),{-1.875,-2.25,1.875,2.25});
    check(r["gradients"]["values"][1],"scale",Json::array({2}),{-1.5,3.5});
    check(r["gradients"]["values"][2],"bias",Json::array({2}),{3,7});
    auto q=layer;q["nodes"][3]["inputs"]=Json::array({"x","scale","scale"});
    r=tensor_graph_request(opts,q);
    check(r["outputs"][0],"y",Json::array({2,2}),{1,1,6,6});
    check(r["outputs"][1],"loss",Json::array(),{45});
    check(r["gradients"]["values"][1],"scale",Json::array({2}),{1.5,10.5});
    auto rms=layer;rms["nodes"][0]["value"]=Json::array({Json::array({0,0}),Json::array({2,2})});
    rms["nodes"][3]["op"]="rms_norm_affine";rms["nodes"][3]["inputs"]=Json::array({"x","scale"});rms["nodes"][3]["epsilon"]=2;
    r=tensor_graph_request(opts,rms);
    check(r["outputs"][0],"y",Json::array({2,2}),{0,0,4,4});
    check(r["outputs"][1],"loss",Json::array(),{28});
    check(r["gradients"]["values"][0],"x",Json::array({2,2}),{1,2,3,4});
    check(r["gradients"]["values"][1],"scale",Json::array({2}),{0,7});
    q=layer;q["nodes"][3].erase("axis");
    r=tensor_graph_request(opts,q);
    check(r["outputs"][0],"y",Json::array({2,2}),{0,1,0,1});
    for(const auto* kind:{"layer_norm","rms_norm"}) {
        q=layer;q["nodes"][3]["op"]=kind;q["nodes"][3]["inputs"]=Json::array({"x"});
        r=tensor_graph_request(opts,q);
        if(string(kind)=="layer_norm")check(r["outputs"][0],"y",Json::array({2,2}),{-.5,-.5,.5,.5});
        else check(r["outputs"][0],"y",Json::array({2,2}),{1/std::sqrt(8.),3/std::sqrt(20.),3/std::sqrt(8.),5/std::sqrt(20.)});
    }
    auto reject=[&](const Options& opt,const Json& req,const char* code,const char* message){
        bool caught=false;try{(void)tensor_graph_request(opt,req);}
        catch(const internal::Failure& e){if(e.code!=code || string(e.what())!=message)std::cerr<<e.code<<": "<<e.what()<<"; expected "<<message<<"\n";assert(e.code==code && string(e.what())==message);caught=true;}
        assert(caught);
    };
    q=layer;q["nodes"][3]["inputs"]=Json::array({"x","scale"});reject(opts,q,"tensor-input","incorrect graph operation input count");
    q=rms;q["nodes"][3]["inputs"].push_back("bias");reject(opts,q,"tensor-input","incorrect graph operation input count");
    q=layer;q["nodes"][3]["epsilon"]=0;reject(opts,q,"tensor-input","epsilon must be positive");
    q=layer;q["nodes"][3]["axis"]=2;reject(opts,q,"tensor-graph","Graph axis outside shape");
    q=layer;q["nodes"][1]["value"]=Json::array({2});reject(opts,q,"tensor-graph","Normalization scale shape differs");
    q=layer;q["nodes"][2]["value"]=Json::array({1});reject(opts,q,"tensor-graph","Normalization bias shape differs");
    q=layer;q["nodes"][1].erase("value");q["nodes"][1]["shape"]=Json::array({2});q["nodes"][1]["values"]=Json::array({2,4});q["nodes"][1]["dtype"]="u8";reject(opts,q,"tensor-graph","Normalization scale must have dtype F32");
    q=layer;q["nodes"][2].erase("value");q["nodes"][2]["shape"]=Json::array({2});q["nodes"][2]["values"]=Json::array({1,0});q["nodes"][2]["dtype"]="u8";reject(opts,q,"tensor-graph","Normalization bias must have dtype F32");
    q=layer;q["nodes"][3]["keepDims"]=true;reject(opts,q,"tensor-input","layer_norm_affine preserves input shape without keepDims");
    q=rms;q["nodes"][3]["keepDims"]=false;reject(opts,q,"tensor-input","rms_norm_affine preserves input shape without keepDims");
    Options ggml=opts;ggml.tensor_backend="ggml";
    reject(ggml,layer,"tensor-backend","layer_norm_affine graph operation requires the CPU backend");
    reject(ggml,rms,"tensor-backend","rms_norm_affine graph operation requires the CPU backend");
}
