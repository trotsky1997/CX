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
       "nodes":[{"id":"x","op":"input","shape":[1,1,3,3],"values":[1,2,3,4,5,6,7,8,9]},
                {"id":"pool","op":"max_adaptive_pool2d","inputs":["x"],"size":[2,2]},
                {"id":"seed","op":"constant","shape":[1,1,2,2],"values":[4,8,12,16]},
                {"id":"w","op":"mul","inputs":["pool","seed"]},
                {"id":"loss","op":"sum","inputs":["w"]}],
       "outputs":["pool","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    auto r=tensor_graph_request(opts,request);
    check(r["outputs"][0],"pool",Json::array({1,1,2,2}),Json::array({5,6,8,9}));
    check(r["outputs"][1],"loss",Json::array(),Json::array({308}));
    check(r["gradients"]["values"][0],"x",Json::array({1,1,3,3}),Json::array({0,0,0,0,4,8,0,12,16}));
    auto shared=request;shared["nodes"][0]["values"][4]=10;
    auto sw=tensor_graph_request(opts,shared);
    check(sw["outputs"][0],"pool",Json::array({1,1,2,2}),Json::array({10,10,10,10}));
    check(sw["outputs"][1],"loss",Json::array(),Json::array({400}));
    check(sw["gradients"]["values"][0],"x",Json::array({1,1,3,3}),Json::array({0,0,0,0,40,0,0,0,0}));
    auto ties=request;ties["nodes"][0]["values"]=Json::array({-3,-3,-3,-3,-3,-3,-3,-3,-3});
    auto tr=tensor_graph_request(opts,ties);
    check(tr["outputs"][0],"pool",Json::array({1,1,2,2}),Json::array({-3,-3,-3,-3}));
    check(tr["outputs"][1],"loss",Json::array(),Json::array({-120}));
    check(tr["gradients"]["values"][0],"x",Json::array({1,1,3,3}),Json::array({4,8,0,12,16,0,0,0,0}));
    const auto up=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","shape":[1,1,1,2],"values":[2,6]},
                {"id":"pool","op":"max_adaptive_pool2d","inputs":["x"],"size":[1,3]},
                {"id":"seed","op":"constant","shape":[1,1,1,3],"values":[1,4,5]},
                {"id":"w","op":"mul","inputs":["pool","seed"]},
                {"id":"loss","op":"sum","inputs":["w"]}],
       "outputs":["pool","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    auto u=tensor_graph_request(opts,up);
    check(u["outputs"][0],"pool",Json::array({1,1,1,3}),Json::array({2,6,6}));
    check(u["outputs"][1],"loss",Json::array(),Json::array({56}));
    check(u["gradients"]["values"][0],"x",Json::array({1,1,1,2}),Json::array({1,9}));
    const auto empty=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","shape":[0,1,3,3],"values":[]},
                {"id":"pool","op":"max_adaptive_pool2d","inputs":["x"],"size":[2,2]},
                {"id":"loss","op":"sum","inputs":["pool"]}],
       "outputs":["pool","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    auto e=tensor_graph_request(opts,empty);
    check(e["outputs"][0],"pool",Json::array({0,1,2,2}),Json::array());
    check(e["outputs"][1],"loss",Json::array(),Json::array({0}));
    check(e["gradients"]["values"][0],"x",Json::array({0,1,3,3}),Json::array());
    const auto oversized=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","shape":[1,1,1,1],"values":[1]},
                {"id":"pool","op":"max_adaptive_pool2d","inputs":["x"],"size":[1025,1025]}],
       "outputs":["pool"]})");
    const auto nan=Json::parse(R"({
       "nodes":[{"id":"n","op":"input","shape":[1,1,1,2],"values":[0,2]},
                {"id":"d","op":"constant","shape":[1,1,1,2],"values":[0,1]},
                {"id":"x","op":"div","inputs":["n","d"]},
                {"id":"pool","op":"max_adaptive_pool2d","inputs":["x"],"size":[1,1]},
                {"id":"loss","op":"sum","inputs":["pool"]}],
       "outputs":["pool","loss"]})");
    auto nf=tensor_graph_request(opts,nan);
    check(nf["outputs"][0],"pool",Json::array({1,1,1,1}),Json::array({nullptr}));
    check(nf["outputs"][1],"loss",Json::array(),Json::array({nullptr}));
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
    auto bad=request;bad["nodes"][1].erase("size");
    reject(opts,bad,"tensor-input","max_adaptive_pool2d requires size [height,width]");
    for(const auto& value:{Json(2),Json::array({2}),Json::array({2,2,2})}) {
        bad=request;bad["nodes"][1]["size"]=value;
        reject(opts,bad,"tensor-input","adaptive pool size must contain [height,width]");
    }
    for(const auto& value:{Json(-1),Json(1.5),Json(true),Json("2"),Json(nullptr),Json(1048577)}) {
        bad=request;bad["nodes"][1]["size"]=Json::array({2,value});
        reject(opts,bad,"tensor-input","expected a bounded nonnegative integer");
    }
    bad=request;bad["nodes"][1]["size"]=Json::array({2,0});
    reject(opts,bad,"tensor-input","adaptive pool size dimensions must be positive");
    for(const auto* option:{"axis","keepDims","epsilon","kernel","stride","padding","coordinateMode","countIncludePad"}) {
        bad=request;bad["nodes"][1][option]=0;
        reject(opts,bad,"tensor-input",("max_adaptive_pool2d uses explicit NCHW output size without "+string(option)).c_str());
    }
    bad=request;bad["nodes"][0]["shape"]=Json::array({3,3});
    reject(opts,bad,"tensor-graph","adaptive pooling requires an NCHW rank-4 tensor");
    bad=request;bad["nodes"][0]["shape"]=Json::array({1,1,0,3});bad["nodes"][0]["values"]=Json::array();
    reject(opts,bad,"tensor-graph","adaptive pooling dimensions must be positive");
    bad=request;bad["nodes"][0]["dtype"]="u8";
    reject(opts,bad,"tensor-graph","Graph operations require f32");
    bad=request;bad["nodes"][1]["inputs"]=Json::array({"x","x"});
    reject(opts,bad,"tensor-input","incorrect graph operation input count");
    reject(opts,oversized,"tensor-graph","output exceeds element limit");
    bad=nan;bad["gradients"]={{"loss","loss"},{"wrt",Json::array({"x"})}};
    reject(opts,bad,"tensor-graph","Adaptive max pooling derivative is unavailable for a window containing NaN");
    Options ggml=opts;ggml.tensor_backend="ggml";
    reject(ggml,request,"tensor-backend","max_adaptive_pool2d graph operation requires the CPU backend");
}
