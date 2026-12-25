// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
using namespace cx;
void check(const Json& t,const char* id,Json shape,Json values) {
    assert(t["id"]==id && t["dtype"]=="f32" && t["shape"]==shape && t["values"]==values);
}
int main() {
    Options opts;opts.tensor_backend="cpu";
    const auto request=Json::parse(R"({
       "nodes":[{"id":"p","op":"input","value":[[1,3],[0,-2]]},
                {"id":"t","op":"input","dtype":"f32","value":[[0,1],[0,2]]},
                {"id":"mse","op":"mean_squared_error","inputs":["p","t"]},
                {"id":"same","op":"mean_squared_error","inputs":["p","p"]},
                {"id":"s","op":"constant","value":3},
                {"id":"weighted","op":"mul","inputs":["mse","s"]},
                {"id":"loss","op":"add","inputs":["weighted","same"]}],
       "outputs":["mse","same","loss"],"gradients":{"loss":"loss","wrt":["p","t"]}})");
    auto r=tensor_graph_request(opts,request);
    check(r["outputs"][0],"mse",Json::array(),Json::array({5.25}));
    check(r["outputs"][1],"same",Json::array(),Json::array({0}));
    check(r["outputs"][2],"loss",Json::array(),Json::array({15.75}));
    check(r["gradients"]["values"][0],"p",Json::array({2,2}),Json::array({1.5,3,0,-6}));
    check(r["gradients"]["values"][1],"t",Json::array({2,2}),Json::array({-1.5,-3,0,6}));
    const auto scalar=Json::parse(R"({
       "nodes":[{"id":"p","op":"input","value":4},{"id":"t","op":"input","value":1},
                {"id":"mse","op":"mean_squared_error","inputs":["p","t"]}],
       "outputs":["mse"],"gradients":{"loss":"mse","wrt":["p","t"]}})");
    auto s=tensor_graph_request(opts,scalar);
    check(s["outputs"][0],"mse",Json::array(),Json::array({9}));
    check(s["gradients"]["values"][0],"p",Json::array(),Json::array({6}));
    check(s["gradients"]["values"][1],"t",Json::array(),Json::array({-6}));
    auto reject=[&](const Options& opt,const Json& req,const char* code,const char* message) {
        bool caught=false;
        try {(void)tensor_graph_request(opt,req);}
        catch(const internal::Failure& e){assert(e.code==code && string(e.what())==message);caught=true;}
        assert(caught);
    };
    auto bad=request;bad["nodes"][1]["value"]=Json::array({0,1});
    reject(opts,bad,"tensor-graph","MSE input shapes differ");
    bad=request;bad["nodes"][1]["dtype"]="u8";bad["nodes"][1]["shape"]=Json::array({2,2});
    bad["nodes"][1].erase("value");bad["nodes"][1]["values"]=Json::array({0,1,0,2});
    reject(opts,bad,"tensor-graph","Graph operations require f32");
    bad=request;bad["nodes"][2]["inputs"]=Json::array({"p"});
    reject(opts,bad,"tensor-input","incorrect graph operation input count");
    for(const auto& option:{"axis","keepDims","epsilon"}) {
        bad=request;bad["nodes"][2][option]=0;
        reject(opts,bad,"tensor-input","mean_squared_error always reduces all elements without axis, keepDims or epsilon");
    }
    const auto empty=Json::parse(R"({
       "nodes":[{"id":"p","op":"input","shape":[2,0],"values":[]},
                {"id":"t","op":"input","shape":[2,0],"values":[]},
                {"id":"mse","op":"mean_squared_error","inputs":["p","t"]}],
       "outputs":["mse"]})");
    reject(opts,empty,"tensor-graph","MSE input is empty");
    const auto nonfinite=Json::parse(R"({
       "nodes":[{"id":"a","op":"input","value":0},{"id":"b","op":"constant","value":0},
                {"id":"p","op":"div","inputs":["a","b"]},
                {"id":"t","op":"input","value":1},
                {"id":"mse","op":"mean_squared_error","inputs":["p","t"]}],
       "outputs":["mse"]})");
    reject(opts,nonfinite,"tensor-graph","MSE inputs must be finite");
    bad=scalar;bad["nodes"][0]["value"]=1e20;
    reject(opts,bad,"tensor-graph","MSE loss is outside finite f32");
    Options ggml=opts;ggml.tensor_backend="ggml";
    reject(ggml,scalar,"tensor-backend","mean_squared_error graph operation requires the CPU backend");
}
