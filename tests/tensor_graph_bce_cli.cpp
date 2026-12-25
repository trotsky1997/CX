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
       "nodes":[{"id":"p","op":"input","value":[2,-2]},
                {"id":"t","op":"input","dtype":"f32","value":[1,0]},
                {"id":"bce","op":"mean_bce_with_logits","inputs":["p","t"]},
                {"id":"s","op":"constant","value":2},
                {"id":"loss","op":"mul","inputs":["bce","s"]}],
       "outputs":["bce","loss"],"gradients":{"loss":"loss","wrt":["p","t"]}})");
    const double value=std::log1p(std::exp(-2.0));
    const double tail=std::exp(-2.0)/(1+std::exp(-2.0));
    auto r=tensor_graph_request(opts,request);
    check(r["outputs"][0],"bce",Json::array(),{value});
    check(r["outputs"][1],"loss",Json::array(),{2*value});
    check(r["gradients"]["values"][0],"p",Json::array({2}),{-tail,tail});
    check(r["gradients"]["values"][1],"t",Json::array({2}),{-2,2});
    const auto extreme=Json::parse(R"({
       "nodes":[{"id":"p","op":"input","value":[100,-100]},
                {"id":"t","op":"input","value":[1,0]},
                {"id":"loss","op":"mean_bce_with_logits","inputs":["p","t"]}],
       "outputs":["loss"],"gradients":{"loss":"loss","wrt":["p","t"]}})");
    auto e=tensor_graph_request(opts,extreme);
    const auto& loss=e["outputs"][0];
    assert(loss["dtype"]=="f32" && loss["shape"]==Json::array());
    const double v=loss["values"][0].get<double>();
    assert(v>0 && v<1e-42);
    const auto& gp=e["gradients"]["values"][0];
    assert(gp["dtype"]=="f32" && gp["shape"]==Json::array({2}) && gp["values"][0].get<double>()<0 && gp["values"][1].get<double>()>0);
    check(e["gradients"]["values"][1],"t",Json::array({2}),{-50,50});
    const auto alias=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","value":0},
                {"id":"loss","op":"mean_bce_with_logits","inputs":["x","x"]}],
       "outputs":["loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    auto a=tensor_graph_request(opts,alias);
    check(a["outputs"][0],"loss",Json::array(),{std::log(2.0)});
    check(a["gradients"]["values"][0],"x",Json::array(),{0.5});
    auto reject=[&](const Options& opt,const Json& req,const char* code,const char* message) {
        bool caught=false;
        try {(void)tensor_graph_request(opt,req);}
        catch(const internal::Failure& e){assert(e.code==code && string(e.what())==message);caught=true;}
        assert(caught);
    };
    auto bad=request;bad["nodes"][1]["value"]=0;
    reject(opts,bad,"tensor-graph","Loss input shapes differ");
    bad=request;bad["nodes"][1]["dtype"]="u8";bad["nodes"][1]["shape"]=Json::array({2});
    bad["nodes"][1].erase("value");bad["nodes"][1]["values"]=Json::array({1,0});
    reject(opts,bad,"tensor-graph","Graph operations require f32");
    bad=request;bad["nodes"][2]["inputs"]=Json::array({"p"});
    reject(opts,bad,"tensor-input","incorrect graph operation input count");
    for(const auto& option:{"axis","keepDims","epsilon"}) {
        bad=request;bad["nodes"][2][option]=0;
        reject(opts,bad,"tensor-input","mean_bce_with_logits always reduces all elements without axis, keepDims or epsilon");
    }
    bad=request;bad["nodes"][2]["delta"]=1;
    reject(opts,bad,"tensor-input","mean_bce_with_logits does not accept delta");
    for(double t:{-0.1,1.1}) {
        bad=request;bad["nodes"][1]["value"][0]=t;
        reject(opts,bad,"tensor-graph","BCE targets must be in [0, 1]");
    }
    const auto empty=Json::parse(R"({
       "nodes":[{"id":"p","op":"input","shape":[0],"values":[]},
                {"id":"t","op":"input","shape":[0],"values":[]},
                {"id":"loss","op":"mean_bce_with_logits","inputs":["p","t"]}],"outputs":["loss"]})");
    reject(opts,empty,"tensor-graph","Mean loss input is empty");
    const auto nonfinite=Json::parse(R"({
       "nodes":[{"id":"a","op":"input","value":1},{"id":"b","op":"constant","value":0},
                {"id":"p","op":"div","inputs":["a","b"]},{"id":"t","op":"input","value":1},
                {"id":"loss","op":"mean_bce_with_logits","inputs":["p","t"]}],"outputs":["loss"]})");
    reject(opts,nonfinite,"tensor-graph","Loss inputs must be finite");
    Options ggml=opts;ggml.tensor_backend="ggml";
    reject(ggml,extreme,"tensor-backend","mean_bce_with_logits graph operation requires the CPU backend");
}
