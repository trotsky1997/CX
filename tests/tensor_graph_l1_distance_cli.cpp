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
       "nodes":[{"id":"x","op":"input","value":[[3,-4],[0,0]]},
                {"id":"y","op":"input","dtype":"f32","value":[[0,0]]},
                {"id":"rows","op":"l1_distance","inputs":["x","y"]},
                {"id":"cols","op":"l1_distance","inputs":["x","y"],"axis":0,"keepDims":true},
                {"id":"rw","op":"constant","value":[2,3]},
                {"id":"cw","op":"constant","value":[[2,3]]},
                {"id":"r","op":"dot","inputs":["rows","rw"]},
                {"id":"c","op":"dot","inputs":["cols","cw"]},
                {"id":"cs","op":"sum","inputs":["c"]},
                {"id":"loss","op":"add","inputs":["r","cs"]}],
       "outputs":["rows","cols","loss"],"gradients":{"loss":"loss","wrt":["x","y"]}})");
    auto r=tensor_graph_request(opts,request);
    check(r["outputs"][0],"rows",Json::array({2}),Json::array({7,0}));
    check(r["outputs"][1],"cols",Json::array({1,2}),Json::array({3,4}));
    check(r["outputs"][2],"loss",Json::array(),Json::array({32}));
    check(r["gradients"]["values"][0],"x",Json::array({2,2}),Json::array({4,-5,0,0}));
    check(r["gradients"]["values"][1],"y",Json::array({1,2}),Json::array({-4,5}));
    const auto cancel=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","value":[[1e-20],[-1e-20],[3]]},
                {"id":"y","op":"input","value":0},
                {"id":"d","op":"l1_distance","inputs":["x","y"]},
                {"id":"seed","op":"constant","value":[1e20,1e20,3]},
                {"id":"e","op":"input","shape":[2,0],"values":[]},
                {"id":"empty","op":"l1_distance","inputs":["e","y"],"keepDims":true},
                {"id":"es","op":"sum","inputs":["empty"]},
                {"id":"l","op":"dot","inputs":["d","seed"]},
                {"id":"loss","op":"add","inputs":["l","es"]}],
       "outputs":["d","empty","loss"],"gradients":{"loss":"loss","wrt":["x","y","e"]}})");
    auto cr=tensor_graph_request(opts,cancel);
    const auto& dist=cr["outputs"][0];
    assert(dist["dtype"]=="f32" && dist["shape"]==Json::array({3}) && dist["values"].size()==3);
    assert(std::abs(dist["values"][0].get<double>()/1e-20-1)<1e-6);
    assert(std::abs(dist["values"][1].get<double>()/1e-20-1)<1e-6 && dist["values"][2]==3);
    check(cr["outputs"][1],"empty",Json::array({2,1}),Json::array({0,0}));
    check(cr["outputs"][2],"loss",Json::array(),Json::array({11}));
    const auto& x=cr["gradients"]["values"][0];
    assert(x["dtype"]=="f32" && x["shape"]==Json::array({3,1}) && x["values"].size()==3);
    assert(std::abs(x["values"][0].get<double>()/1e20-1)<1e-6);
    assert(std::abs(x["values"][1].get<double>()/(-1e20)-1)<1e-6 && x["values"][2]==3);
    check(cr["gradients"]["values"][1],"y",Json::array(),Json::array({-3}));
    check(cr["gradients"]["values"][2],"e",Json::array({2,0}),Json::array());
    const auto nonfinite=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","value":[[0,1],[0,0]]},
                {"id":"den","op":"constant","value":[[0,1],[1,1]]},
                {"id":"v","op":"div","inputs":["x","den"]},
                {"id":"y","op":"input","value":[[0,0]]},
                {"id":"d","op":"l1_distance","inputs":["v","y"]},
                {"id":"loss","op":"sum","inputs":["d"]}],
       "outputs":["d","loss"],"gradients":{"loss":"loss","wrt":["v","y"]}})");
    auto nf=tensor_graph_request(opts,nonfinite);
    check(nf["outputs"][0],"d",Json::array({2}),Json::array({nullptr,0}));
    check(nf["outputs"][1],"loss",Json::array(),Json::array({nullptr}));
    check(nf["gradients"]["values"][0],"v",Json::array({2,2}),Json::array({nullptr,nullptr,0,0}));
    check(nf["gradients"]["values"][1],"y",Json::array({1,2}),Json::array({nullptr,nullptr}));
    auto reject=[&](const Options& opt,const Json& req,const char* code,const char* message) {
        bool caught=false;
        try {(void)tensor_graph_request(opt,req);}
        catch(const internal::Failure& e){assert(e.code==code && string(e.what())==message);caught=true;}
        assert(caught);
    };
    auto bad=request;bad["nodes"][2]["axis"]=2;
    reject(opts,bad,"tensor-graph","Distance axis is outside the broadcast rank");
    bad=request;bad["nodes"][2]["axis"]=-1;
    reject(opts,bad,"tensor-input","expected a bounded nonnegative integer");
    bad=request;bad["nodes"][2]["keepDims"]=1;
    reject(opts,bad,"tensor-input","keepDims must be a boolean");
    bad=request;bad["nodes"][2]["epsilon"]=0.01;
    reject(opts,bad,"tensor-input","l1_distance does not accept epsilon");
    bad=request;bad["nodes"][2]["inputs"]=Json::array({"x"});
    reject(opts,bad,"tensor-input","incorrect graph operation input count");
    bad=request;bad["nodes"][0]["value"]=1;bad["nodes"][1]["value"]=2;
    reject(opts,bad,"tensor-graph","Scalar tensors have no valid distance axis");
    bad=request;bad["nodes"][1]["value"]=Json::array({0,0,0});
    reject(opts,bad,"tensor-graph","shapes cannot broadcast");
    bad=request;bad["nodes"][1]["dtype"]="u8";bad["nodes"][1]["shape"]=Json::array({1,2});
    bad["nodes"][1].erase("value");bad["nodes"][1]["values"]=Json::array({0,0});
    reject(opts,bad,"tensor-graph","Graph operations require f32");
    Options ggml=opts;ggml.tensor_backend="ggml";
    reject(ggml,cancel,"tensor-backend","l1_distance graph operation requires the CPU backend");
}
