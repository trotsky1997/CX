// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
#include <cmath>
using namespace cx;
void check(const Json& t,const char* id,Json shape,Json values) {
    assert(t["id"]==id && t["dtype"]=="f32" && t["shape"]==shape && t["values"]==values);
}
int main() {
    Options opts;opts.tensor_backend="cpu";
    const auto request=Json::parse(R"({
       "nodes":[{"id":"p","op":"input","value":[[0.5,2],[-3,5]]},
                {"id":"t","op":"input","dtype":"f32","value":[[0,0],[0,0]]},
                {"id":"h","op":"mean_huber_loss","inputs":["p","t"],"delta":2},
                {"id":"same","op":"mean_huber_loss","inputs":["p","p"],"delta":2},
                {"id":"s","op":"constant","value":4},
                {"id":"weighted","op":"mul","inputs":["h","s"]},
                {"id":"loss","op":"add","inputs":["weighted","same"]}],
       "outputs":["h","same","loss"],"gradients":{"loss":"loss","wrt":["p","t"]}})");
    auto r=tensor_graph_request(opts,request);
    check(r["outputs"][0],"h",Json::array(),Json::array({3.53125}));
    check(r["outputs"][1],"same",Json::array(),Json::array({0}));
    check(r["outputs"][2],"loss",Json::array(),Json::array({14.125}));
    check(r["gradients"]["values"][0],"p",Json::array({2,2}),Json::array({0.5,2,-2,2}));
    check(r["gradients"]["values"][1],"t",Json::array({2,2}),Json::array({-0.5,-2,2,-2}));
    const auto large=Json::parse(R"({
       "nodes":[{"id":"p","op":"input","value":1e20},{"id":"t","op":"input","value":0},
                {"id":"h","op":"mean_huber_loss","inputs":["p","t"]}],
       "outputs":["h"],"gradients":{"loss":"h","wrt":["p","t"]}})");
    auto l=tensor_graph_request(opts,large);
    const auto& h=l["outputs"][0];
    assert(h["dtype"]=="f32" && h["shape"]==Json::array());
    assert(std::abs(h["values"][0].get<double>()/1e20-1)<1e-6);
    check(l["gradients"]["values"][0],"p",Json::array(),Json::array({1}));
    check(l["gradients"]["values"][1],"t",Json::array(),Json::array({-1}));
    auto reject=[&](const Options& opt,const Json& req,const char* code,const char* message) {
        bool caught=false;
        try {(void)tensor_graph_request(opt,req);}
        catch(const internal::Failure& e){assert(e.code==code && string(e.what())==message);caught=true;}
        assert(caught);
    };
    auto bad=request;bad["nodes"][1]["value"]=Json::array({0,1});
    reject(opts,bad,"tensor-graph","Loss input shapes differ");
    bad=request;bad["nodes"][1]["dtype"]="u8";bad["nodes"][1]["shape"]=Json::array({2,2});
    bad["nodes"][1].erase("value");bad["nodes"][1]["values"]=Json::array({0,0,0,0});
    reject(opts,bad,"tensor-graph","Graph operations require f32");
    bad=request;bad["nodes"][2]["inputs"]=Json::array({"p"});
    reject(opts,bad,"tensor-input","incorrect graph operation input count");
    for(const auto& option:{"axis","keepDims","epsilon"}) {
        bad=request;bad["nodes"][2][option]=0;
        reject(opts,bad,"tensor-input","mean_huber_loss always reduces all elements without axis, keepDims or epsilon");
    }
    for(const auto& d:{Json(0),Json(-1),Json(1e-100)}) {
        bad=request;bad["nodes"][2]["delta"]=d;
        reject(opts,bad,"tensor-input","Huber delta must be finite and positive");
    }
    for(const auto& d:{Json("2"),Json(true),Json(nullptr)}) {
        bad=request;bad["nodes"][2]["delta"]=d;
        reject(opts,bad,"tensor-input","tensor elements must be numbers");
    }
    bad=request;bad["nodes"][2]["delta"]=1e100;
    reject(opts,bad,"tensor-input","tensor element is outside finite F32");
    const auto empty=Json::parse(R"({
       "nodes":[{"id":"p","op":"input","shape":[2,0],"values":[]},
                {"id":"t","op":"input","shape":[2,0],"values":[]},
                {"id":"h","op":"mean_huber_loss","inputs":["p","t"]}],"outputs":["h"]})");
    reject(opts,empty,"tensor-graph","Mean loss input is empty");
    const auto nonfinite=Json::parse(R"({
       "nodes":[{"id":"a","op":"input","value":1},{"id":"b","op":"constant","value":0},
                {"id":"p","op":"div","inputs":["a","b"]},{"id":"t","op":"input","value":1},
                {"id":"h","op":"mean_huber_loss","inputs":["p","t"]}],"outputs":["h"]})");
    reject(opts,nonfinite,"tensor-graph","Loss inputs must be finite");
    Options ggml=opts;ggml.tensor_backend="ggml";
    reject(ggml,large,"tensor-backend","mean_huber_loss graph operation requires the CPU backend");
}
