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
       "nodes":[{"id":"p","op":"input","value":[[1,3],[-3,2]]},
                {"id":"t","op":"input","dtype":"f32","value":[[1,1],[0,1]]},
                {"id":"mae","op":"mean_absolute_error","inputs":["p","t"]},
                {"id":"same","op":"mean_absolute_error","inputs":["p","p"]},
                {"id":"s","op":"constant","value":4},
                {"id":"weighted","op":"mul","inputs":["mae","s"]},
                {"id":"loss","op":"add","inputs":["weighted","same"]}],
       "outputs":["mae","same","loss"],"gradients":{"loss":"loss","wrt":["p","t"]}})");
    auto report=tensor_graph_request(opts,request);
    check(report["outputs"][0],"mae",Json::array(),Json::array({1.5}));
    check(report["outputs"][1],"same",Json::array(),Json::array({0}));
    check(report["outputs"][2],"loss",Json::array(),Json::array({6}));
    check(report["gradients"]["values"][0],"p",Json::array({2,2}),Json::array({0,1,-1,1}));
    check(report["gradients"]["values"][1],"t",Json::array({2,2}),Json::array({0,-1,1,-1}));
    const auto large=Json::parse(R"({
       "nodes":[{"id":"p","op":"input","value":1e20},{"id":"t","op":"input","value":0},
                {"id":"mae","op":"mean_absolute_error","inputs":["p","t"]}],
       "outputs":["mae"],"gradients":{"loss":"mae","wrt":["p","t"]}})");
    auto l=tensor_graph_request(opts,large);
    const auto& m=l["outputs"][0];
    assert(m["dtype"]=="f32" && m["shape"]==Json::array());
    assert(std::abs(m["values"][0].get<double>()/1e20-1)<1e-6);
    check(l["gradients"]["values"][0],"p",Json::array(),Json::array({1}));
    check(l["gradients"]["values"][1],"t",Json::array(),Json::array({-1}));
    auto reject=[&](const Options& opt,const Json& req,const char* code,const char* message) {
        bool caught=false;
        try {(void)tensor_graph_request(opt,req);}
        catch(const internal::Failure& e){assert(e.code==code && string(e.what())==message);caught=true;}
        assert(caught);
    };
    auto bad=request;bad["nodes"][1]["value"]=Json::array({1,1});
    reject(opts,bad,"tensor-graph","Loss input shapes differ");
    bad=request;bad["nodes"][1]["dtype"]="u8";bad["nodes"][1]["shape"]=Json::array({2,2});
    bad["nodes"][1].erase("value");bad["nodes"][1]["values"]=Json::array({1,1,0,1});
    reject(opts,bad,"tensor-graph","Graph operations require f32");
    bad=request;bad["nodes"][2]["inputs"]=Json::array({"p"});
    reject(opts,bad,"tensor-input","incorrect graph operation input count");
    for(const auto& option:{"axis","keepDims","epsilon"}) {
        bad=request;bad["nodes"][2][option]=0;
        reject(opts,bad,"tensor-input","mean_absolute_error always reduces all elements without axis, keepDims or epsilon");
    }
    bad=request;bad["nodes"][2]["delta"]=1;
    reject(opts,bad,"tensor-input","mean_absolute_error does not accept delta");
    const auto empty=Json::parse(R"({
       "nodes":[{"id":"p","op":"input","shape":[0,2],"values":[]},
                {"id":"t","op":"input","shape":[0,2],"values":[]},
                {"id":"mae","op":"mean_absolute_error","inputs":["p","t"]}],"outputs":["mae"]})");
    reject(opts,empty,"tensor-graph","Mean loss input is empty");
    const auto nonfinite=Json::parse(R"({
       "nodes":[{"id":"a","op":"input","value":0},{"id":"b","op":"constant","value":0},
                {"id":"p","op":"div","inputs":["a","b"]},{"id":"t","op":"input","value":1},
                {"id":"mae","op":"mean_absolute_error","inputs":["p","t"]}],"outputs":["mae"]})");
    reject(opts,nonfinite,"tensor-graph","Loss inputs must be finite");
    bad=large;bad["nodes"][0]["value"]=3.4028234663852886e38;bad["nodes"][1]["value"]=-3.4028234663852886e38;
    reject(opts,bad,"tensor-graph","Mean loss is outside finite F32");
    Options ggml=opts;ggml.tensor_backend="ggml";
    reject(ggml,large,"tensor-backend","mean_absolute_error graph operation requires the CPU backend");
}
