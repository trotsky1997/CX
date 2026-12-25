// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
#include <algorithm>
using namespace cx;
void check(const Json& t,const char* id,Json shape,Json values) {
    assert(t["id"]==id && t["dtype"]=="f32" && t["shape"]==shape && t["values"]==values);
}
void close(const Json& t,const char* id,Json shape,std::initializer_list<double> values) {
    assert(t["id"]==id && t["dtype"]=="f32" && t["shape"]==shape && t["values"].size()==values.size());
    std::size_t i=0;
    for(double v:values)
        assert(std::abs(t["values"][i++].get<double>()-v)<=std::max(1e-14,1e-6*std::abs(v)));
}
int main() {
    Options opts;opts.tensor_backend="cpu";
    const auto request=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","value":[1e-8,-1e-8,-20,1,-0.0]},
                {"id":"y","op":"expm1","inputs":["x"]},
                {"id":"seed","op":"constant","value":[2,3,2,-3,6]},
                {"id":"w","op":"mul","inputs":["y","seed"]},
                {"id":"loss","op":"sum","inputs":["w"]}],
       "outputs":["y","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    auto r=tensor_graph_request(opts,request);
    close(r["outputs"][0],"y",Json::array({5}),{1e-8,-1e-8,-1,std::expm1(1.0),0});
    assert(std::signbit(r["outputs"][0]["values"][4].get<float>()));
    close(r["outputs"][1],"loss",Json::array(),{-1e-8-2-3*std::expm1(1.0)});
    close(r["gradients"]["values"][0],"x",Json::array({5}),{2,3,2*std::exp(-20.0),-3*std::exp(1.0),6});
    const auto nonfinite=Json::parse(R"({
       "nodes":[{"id":"n","op":"input","value":[-1,1,0]},
                {"id":"d","op":"constant","value":[0,0,0]},
                {"id":"x","op":"div","inputs":["n","d"]},
                {"id":"y","op":"expm1","inputs":["x"]},
                {"id":"loss","op":"sum","inputs":["y"]}],
       "outputs":["y","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    auto nf=tensor_graph_request(opts,nonfinite);
    check(nf["outputs"][0],"y",Json::array({3}),Json::array({-1,nullptr,nullptr}));
    check(nf["outputs"][1],"loss",Json::array(),Json::array({nullptr}));
    check(nf["gradients"]["values"][0],"x",Json::array({3}),Json::array({0,nullptr,nullptr}));
    const auto overflow_seed=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","value":[90,1000]},
                {"id":"y","op":"expm1","inputs":["x"]},
                {"id":"seed","op":"constant","value":[1e-10,0]},
                {"id":"w","op":"mul","inputs":["y","seed"]},
                {"id":"loss","op":"sum","inputs":["w"]}],
       "outputs":["y","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    auto ov=tensor_graph_request(opts,overflow_seed);
    check(ov["outputs"][0],"y",Json::array({2}),Json::array({nullptr,nullptr}));
    check(ov["outputs"][1],"loss",Json::array(),Json::array({nullptr}));
    close(ov["gradients"]["values"][0],"x",Json::array({2}),{std::exp(90.0)*static_cast<double>(1e-10f),0});
    const auto shape=Json::parse(R"({
       "nodes":[{"id":"s","op":"input","value":-1e-8},
                {"id":"e","op":"input","shape":[0,2],"values":[]},
                {"id":"a","op":"expm1","inputs":["s"]},
                {"id":"b","op":"expm1","inputs":["e"]},
                {"id":"sum","op":"sum","inputs":["b"]},
                {"id":"loss","op":"add","inputs":["sum","a"]}],
       "outputs":["a","b","loss"],"gradients":{"loss":"loss","wrt":["s","e"]}})");
    auto sh=tensor_graph_request(opts,shape);
    close(sh["outputs"][0],"a",Json::array(),{std::expm1(-1e-8)});
    check(sh["outputs"][1],"b",Json::array({0,2}),Json::array());
    close(sh["outputs"][2],"loss",Json::array(),{std::expm1(-1e-8)});
    check(sh["gradients"]["values"][0],"s",Json::array(),Json::array({1}));
    check(sh["gradients"]["values"][1],"e",Json::array({0,2}),Json::array());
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
    auto bad=request;bad["nodes"][1]["inputs"]=Json::array({"x","x"});
    reject(opts,bad,"tensor-input","incorrect graph operation input count");
    bad=request;bad["nodes"][0].erase("value");bad["nodes"][0]["shape"]=Json::array({5});
    bad["nodes"][0]["dtype"]="u8";bad["nodes"][0]["values"]=Json::array({0,0,1,3,0});
    reject(opts,bad,"tensor-graph","Graph operations require f32");
    for(const auto* field:{"axis","keepDims","epsilon"}) {
        bad=request;bad["nodes"][1][field]=0;
        reject(opts,bad,"tensor-input","expm1 is elementwise without axis, keepDims or epsilon");
    }
    Options ggml=opts;ggml.tensor_backend="ggml";
    reject(ggml,request,"tensor-backend","expm1 graph operation requires the CPU backend");
}
