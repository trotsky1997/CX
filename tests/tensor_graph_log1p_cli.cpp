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
       "nodes":[{"id":"x","op":"input","value":[1e-8,-1e-8,-0.5,3,-0.0]},
                {"id":"y","op":"log1p","inputs":["x"]},
                {"id":"seed","op":"constant","value":[2,3,4,5,6]},
                {"id":"w","op":"mul","inputs":["y","seed"]},
                {"id":"loss","op":"sum","inputs":["w"]}],
       "outputs":["y","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    auto r=tensor_graph_request(opts,request);
    close(r["outputs"][0],"y",Json::array({5}),{1e-8,-1e-8,std::log(.5),std::log(4.0),0});
    assert(std::signbit(r["outputs"][0]["values"][4].get<float>()));
    close(r["outputs"][1],"loss",Json::array(),{-1e-8+4*std::log(.5)+5*std::log(4.0)});
    check(r["gradients"]["values"][0],"x",Json::array({5}),Json::array({2,3,8,1.25,6}));
    const auto nonfinite=Json::parse(R"({
       "nodes":[{"id":"n","op":"input","value":[-1,-2,1,0,-1]},
                {"id":"d","op":"constant","value":[1,1,0,0,0]},
                {"id":"x","op":"div","inputs":["n","d"]},
                {"id":"y","op":"log1p","inputs":["x"]},
                {"id":"loss","op":"sum","inputs":["y"]}],
       "outputs":["y","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    auto nf=tensor_graph_request(opts,nonfinite);
    check(nf["outputs"][0],"y",Json::array({5}),Json::array({nullptr,nullptr,nullptr,nullptr,nullptr}));
    check(nf["outputs"][1],"loss",Json::array(),Json::array({nullptr}));
    check(nf["gradients"]["values"][0],"x",Json::array({5}),Json::array({nullptr,nullptr,0,nullptr,nullptr}));
    const auto shape=Json::parse(R"({
       "nodes":[{"id":"s","op":"input","value":-0.9999999403953552},
                {"id":"e","op":"input","shape":[0,2],"values":[]},
                {"id":"a","op":"log1p","inputs":["s"]},
                {"id":"b","op":"log1p","inputs":["e"]},
                {"id":"sum","op":"sum","inputs":["b"]},
                {"id":"loss","op":"add","inputs":["sum","a"]}],
       "outputs":["a","b","loss"],"gradients":{"loss":"loss","wrt":["s","e"]}})");
    auto sh=tensor_graph_request(opts,shape);
    close(sh["outputs"][0],"a",Json::array(),{std::log1p(-0.9999999403953552)});
    check(sh["outputs"][1],"b",Json::array({0,2}),Json::array());
    close(sh["outputs"][2],"loss",Json::array(),{std::log1p(-0.9999999403953552)});
    check(sh["gradients"]["values"][0],"s",Json::array(),Json::array({16777216}));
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
        reject(opts,bad,"tensor-input","log1p is elementwise without axis, keepDims or epsilon");
    }
    Options ggml=opts;ggml.tensor_backend="ggml";
    reject(ggml,request,"tensor-backend","log1p graph operation requires the CPU backend");
}
