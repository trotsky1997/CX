// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
#include <cmath>
using namespace cx;
void check(const Json& t,const char* id,Json shape,std::initializer_list<double> values) {
    assert(t["id"]==id && t["dtype"]=="f32" && t["shape"]==shape && t["values"].size()==values.size());
    std::size_t i=0;
    for(auto v:values) assert(std::abs(t["values"][i++].get<double>()-v)<1e-6);
}
int main() {
    Options opts;opts.tensor_backend="cpu";
    const auto request=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","value":[[1,0],[0,1],[0,0]]},
                {"id":"y","op":"input","dtype":"f32","value":[[1,1]]},
                {"id":"c","op":"cosine_similarity","inputs":["x","y"]},
                {"id":"w","op":"constant","value":[2,4,7]},
                {"id":"weighted","op":"mul","inputs":["c","w"]},
                {"id":"loss","op":"sum","inputs":["weighted"]}],
       "outputs":["c","loss"],"gradients":{"loss":"loss","wrt":["x","y"]}})");
    const double h=std::sqrt(0.5);
    auto result=tensor_graph_request(opts,request);
    check(result["outputs"][0],"c",Json::array({3}),{h,h,0});
    check(result["outputs"][1],"loss",Json::array(),{6*h});
    check(result["gradients"]["values"][0],"x",Json::array({3,2}),{0,2*h,4*h,0,0,0});
    check(result["gradients"]["values"][1],"y",Json::array({1,2}),{-h,h});
    const auto columns=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","value":[[3,0],[0,4]]},
                {"id":"y","op":"input","value":[[1],[0]]},
                {"id":"c","op":"cosine_similarity","inputs":["x","y"],"axis":0,"keepDims":true},
                {"id":"w","op":"constant","value":[[2,3]]},
                {"id":"weighted","op":"mul","inputs":["c","w"]},
                {"id":"loss","op":"sum","inputs":["weighted"]}],
       "outputs":["c","loss"],"gradients":{"loss":"loss","wrt":["x","y"]}})");
    auto col=tensor_graph_request(opts,columns);
    check(col["outputs"][0],"c",Json::array({1,2}),{1,0});
    check(col["outputs"][1],"loss",Json::array(),{2});
    check(col["gradients"]["values"][0],"x",Json::array({2,2}),{0,0.75,0,0});
    check(col["gradients"]["values"][1],"y",Json::array({2,1}),{0,3});
    const auto empty=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","shape":[2,0],"values":[]},
                {"id":"y","op":"input","shape":[1,0],"values":[]},
                {"id":"c","op":"cosine_similarity","inputs":["x","y"]},
                {"id":"loss","op":"sum","inputs":["c"]}],
       "outputs":["c","loss"],"gradients":{"loss":"loss","wrt":["x","y"]}})");
    auto e=tensor_graph_request(opts,empty);
    check(e["outputs"][0],"c",Json::array({2}),{0,0});
    check(e["outputs"][1],"loss",Json::array(),{0});
    check(e["gradients"]["values"][0],"x",Json::array({2,0}),{});
    check(e["gradients"]["values"][1],"y",Json::array({1,0}),{});
    auto reject=[&](const Options& opt,const Json& req,const char* code,const char* message) {
        bool caught=false;
        try {(void)tensor_graph_request(opt,req);}
        catch(const internal::Failure& e){assert(e.code==code && string(e.what())==message);caught=true;}
        assert(caught);
    };
    auto bad=request;bad["nodes"][2]["axis"]=2;
    reject(opts,bad,"tensor-graph","Cosine axis is outside the broadcast rank");
    bad=request;bad["nodes"][2]["axis"]=-1;
    reject(opts,bad,"tensor-input","expected a bounded nonnegative integer");
    bad=request;bad["nodes"][2]["keepDims"]=1;
    reject(opts,bad,"tensor-input","keepDims must be a boolean");
    bad=request;bad["nodes"][2]["epsilon"]=0.01;
    reject(opts,bad,"tensor-input","cosine_similarity does not accept epsilon");
    bad=request;bad["nodes"][2]["inputs"]=Json::array({"x"});
    reject(opts,bad,"tensor-input","incorrect graph operation input count");
    bad=request;bad["nodes"][0]["value"]=1;bad["nodes"][1]["value"]=2;
    reject(opts,bad,"tensor-graph","Scalar tensors have no valid cosine axis");
    bad=request;bad["nodes"][1]["value"]=Json::array({1,2,3});
    reject(opts,bad,"tensor-graph","shapes cannot broadcast");
    bad=request;bad["nodes"][1]["dtype"]="u8";bad["nodes"][1]["shape"]=Json::array({1,2});
    bad["nodes"][1].erase("value");bad["nodes"][1]["values"]=Json::array({1,1});
    reject(opts,bad,"tensor-graph","Graph operations require f32");
    Options ggml=opts;ggml.tensor_backend="ggml";
    reject(ggml,empty,"tensor-backend","cosine_similarity graph operation requires the CPU backend");
}
