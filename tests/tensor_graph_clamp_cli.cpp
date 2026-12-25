// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
#include <iostream>
using namespace cx;
void check(const Json& t,const char* id,Json shape,Json values) {
    assert(t["id"]==id && t["dtype"]=="f32" && t["shape"]==shape && t["values"]==values);
}
int main() {
    Options opts;opts.tensor_backend="cpu";
    const auto request=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","value":[-3,-1,0,2,3]},
                {"id":"a","op":"clamp","inputs":["x"],"min":-1,"max":2},
                {"id":"b","op":"clamp","inputs":["x"],"min":0,"max":0},
                {"id":"seed","op":"constant","value":[1,2,3,4,5]},
                {"id":"w","op":"mul","inputs":["a","seed"]},
                {"id":"z","op":"mul","inputs":["b","seed"]},
                {"id":"c","op":"sum","inputs":["w"]},
                {"id":"d","op":"sum","inputs":["z"]},
                {"id":"loss","op":"add","inputs":["c","d"]}],
       "outputs":["a","b","c","d","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    auto r=tensor_graph_request(opts,request);
    check(r["outputs"][0],"a",Json::array({5}),Json::array({-1,-1,0,2,2}));
    check(r["outputs"][1],"b",Json::array({5}),Json::array({0,0,0,0,0}));
    check(r["outputs"][2],"c",Json::array(),Json::array({15}));
    check(r["outputs"][3],"d",Json::array(),Json::array({0}));
    check(r["outputs"][4],"loss",Json::array(),Json::array({15}));
    check(r["gradients"]["values"][0],"x",Json::array({5}),Json::array({0,2,3,4,0}));
    const auto nonfinite=Json::parse(R"({
       "nodes":[{"id":"n","op":"input","value":[-1,0,1]},
                {"id":"d","op":"constant","value":[0,0,0]},
                {"id":"x","op":"div","inputs":["n","d"]},
                {"id":"a","op":"clamp","inputs":["x"],"min":-2,"max":3},
                {"id":"loss","op":"sum","inputs":["a"]}],
       "outputs":["a","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    auto nf=tensor_graph_request(opts,nonfinite);
    check(nf["outputs"][0],"a",Json::array({3}),Json::array({-2,nullptr,3}));
    check(nf["outputs"][1],"loss",Json::array(),Json::array({nullptr}));
    check(nf["gradients"]["values"][0],"x",Json::array({3}),Json::array({0,nullptr,0}));
    const auto nonfinite_seed=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","value":[-2,4]},
                {"id":"a","op":"clamp","inputs":["x"],"min":-1,"max":2},
                {"id":"n","op":"constant","value":[1,0]},
                {"id":"d","op":"constant","value":[0,0]},
                {"id":"seed","op":"div","inputs":["n","d"]},
                {"id":"w","op":"mul","inputs":["a","seed"]},
                {"id":"loss","op":"sum","inputs":["w"]}],
       "outputs":["a","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    auto z=tensor_graph_request(opts,nonfinite_seed);
    check(z["outputs"][0],"a",Json::array({2}),Json::array({-1,2}));
    check(z["outputs"][1],"loss",Json::array(),Json::array({nullptr}));
    check(z["gradients"]["values"][0],"x",Json::array({2}),Json::array({0,0}));
    const auto shape=Json::parse(R"({
       "nodes":[{"id":"s","op":"input","value":-4},
                {"id":"e","op":"input","shape":[0,2],"values":[]},
                {"id":"a","op":"clamp","inputs":["s"],"min":-2,"max":2},
                {"id":"b","op":"clamp","inputs":["e"],"min":-2,"max":2},
                {"id":"sum","op":"sum","inputs":["b"]},
                {"id":"loss","op":"add","inputs":["sum","a"]}],
       "outputs":["a","b","loss"],"gradients":{"loss":"loss","wrt":["s","e"]}})");
    auto sh=tensor_graph_request(opts,shape);
    check(sh["outputs"][0],"a",Json::array(),Json::array({-2}));
    check(sh["outputs"][1],"b",Json::array({0,2}),Json::array());
    check(sh["outputs"][2],"loss",Json::array(),Json::array({-2}));
    check(sh["gradients"]["values"][0],"s",Json::array(),Json::array({0}));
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
    for(const auto* field:{"min","max"}) {
        auto bad=request;bad["nodes"][1].erase(field);
        reject(opts,bad,"tensor-input","clamp requires min and max");
        for(const auto& value:{Json("1"),Json(true),Json(nullptr)}) {
            bad=request;bad["nodes"][1][field]=value;
            reject(opts,bad,"tensor-input","tensor elements must be numbers");
        }
        bad=request;bad["nodes"][1][field]=1e100;
        reject(opts,bad,"tensor-input","tensor element is outside finite F32");
    }
    auto bad=request;bad["nodes"][1]["min"]=3;
    reject(opts,bad,"tensor-input","clamp min must not exceed max");
    bad=request;bad["nodes"][1]["min"]=1.000000001;bad["nodes"][1]["max"]=1;
    reject(opts,bad,"tensor-input","clamp min must not exceed max");
    bad=request;bad["nodes"][1]["inputs"]=Json::array({"x","x"});
    reject(opts,bad,"tensor-input","incorrect graph operation input count");
    bad=request;bad["nodes"][0].erase("value");bad["nodes"][0]["shape"]=Json::array({5});
    bad["nodes"][0]["dtype"]="u8";bad["nodes"][0]["values"]=Json::array({3,1,0,2,3});
    reject(opts,bad,"tensor-graph","Graph operations require f32");
    for(const auto* field:{"axis","keepDims","epsilon"}) {
        bad=request;bad["nodes"][1][field]=0;
        reject(opts,bad,"tensor-input","clamp is elementwise without axis, keepDims or epsilon");
    }
    Options ggml=opts;ggml.tensor_backend="ggml";
    reject(ggml,request,"tensor-backend","clamp graph operation requires the CPU backend");
}
