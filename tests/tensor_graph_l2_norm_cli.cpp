// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
#include <cmath>
using namespace cx;
int main() {
    Options opts;opts.tensor_backend="cpu";
    const auto request=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","value":[[3,4],[0,0],[-4,3]]},
                {"id":"rows","op":"l2_norm","inputs":["x"]},
                {"id":"cols","op":"l2_norm","inputs":["x"],"axis":0,"keepDims":true},
                {"id":"rw","op":"constant","value":[5,11,10]},
                {"id":"cw","op":"constant","value":[[10,15]]},
                {"id":"r","op":"mul","inputs":["rows","rw"]},
                {"id":"c","op":"mul","inputs":["cols","cw"]},
                {"id":"rs","op":"sum","inputs":["r"]},
                {"id":"cs","op":"sum","inputs":["c"]},
                {"id":"loss","op":"add","inputs":["rs","cs"]}],
       "outputs":["rows","cols","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    auto report=tensor_graph_request(opts,request);
    const auto& o=report["outputs"];
    assert(o[0]["dtype"]=="f32" && o[0]["shape"]==Json::array({3}) && o[0]["values"]==Json::array({5,0,5}));
    assert(o[1]["dtype"]=="f32" && o[1]["shape"]==Json::array({1,2}) && o[1]["values"]==Json::array({5,5}));
    assert(o[2]["dtype"]=="f32" && o[2]["shape"]==Json::array() && o[2]["values"]==Json::array({200}));
    const auto& g=report["gradients"]["values"][0];
    assert(g["dtype"]=="f32" && g["shape"]==Json::array({3,2}) && g["values"]==Json::array({9,16,0,0,-16,15}));
    const auto edges=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","dtype":"f32","value":[[1e20,0],[1e-20,0]]},
                {"id":"n","op":"l2_norm","inputs":["x"]},
                {"id":"e","op":"input","shape":[2,0],"values":[]},
                {"id":"en","op":"l2_norm","inputs":["e"],"keepDims":true},
                {"id":"xs","op":"sum","inputs":["n"]},
                {"id":"es","op":"sum","inputs":["en"]},
                {"id":"loss","op":"add","inputs":["xs","es"]}],
        "outputs":["n","en"],"gradients":{"loss":"loss","wrt":["x","e"]}})");
    auto edge=tensor_graph_request(opts,edges);
    const auto& n=edge["outputs"][0];
    assert(n["dtype"]=="f32" && n["shape"]==Json::array({2}));
    assert(std::abs((n["values"][0].get<double>()-1e20)/1e20)<1e-6);
    assert(std::abs((n["values"][1].get<double>()-1e-20)/1e-20)<1e-6);
    const auto& en=edge["outputs"][1];
    assert(en["dtype"]=="f32" && en["shape"]==Json::array({2,1}) && en["values"]==Json::array({0,0}));
    assert(edge["gradients"]["values"][0]["values"]==Json::array({1,0,1,0}));
    assert(edge["gradients"]["values"][1]["shape"]==Json::array({2,0}) && edge["gradients"]["values"][1]["values"]==Json::array());
    auto reject=[&](const Options& opt,const Json& req,const char* code,const char* message) {
        bool caught=false;
        try {(void)tensor_graph_request(opt,req);}
        catch(const internal::Failure& e){assert(e.code==code && string(e.what())==message);caught=true;}
        assert(caught);
    };
    auto bad=request;bad["nodes"][1]["axis"]=2;
    reject(opts,bad,"tensor-graph","Norm axis is outside the tensor rank");
    bad=request;bad["nodes"][1]["axis"]=-1;
    reject(opts,bad,"tensor-input","expected a bounded nonnegative integer");
    bad=request;bad["nodes"][2]["keepDims"]=1;
    reject(opts,bad,"tensor-input","keepDims must be a boolean");
    bad=request;bad["nodes"][1]["epsilon"]=0.01;
    reject(opts,bad,"tensor-input","l2_norm does not accept epsilon");
    bad=request;bad["nodes"][1]["inputs"]=Json::array({"x","x"});
    reject(opts,bad,"tensor-input","incorrect graph operation input count");
    bad=request;bad["nodes"][0]["value"]=3;
    reject(opts,bad,"tensor-graph","Scalar tensor has no valid norm axis");
    bad=request;bad["nodes"][0]["dtype"]="u8";bad["nodes"][0]["shape"]=Json::array({3,2});
    bad["nodes"][0].erase("value");bad["nodes"][0]["values"]=Json::array({3,4,0,0,4,3});
    reject(opts,bad,"tensor-graph","Graph operations require f32");
    Options ggml=opts;ggml.tensor_backend="ggml";
    reject(ggml,edges,"tensor-backend","l2_norm graph operation requires the CPU backend");
}
