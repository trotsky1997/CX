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
       "nodes":[{"id":"x","op":"input","shape":[1,4,1,2],"values":[1,2,3,4,5,6,7,8]},
                {"id":"s","op":"pixel_shuffle","inputs":["x"],"scale":2},
                {"id":"u","op":"pixel_unshuffle","inputs":["s"],"scale":2},
                {"id":"a","op":"constant","shape":[1,1,2,4],"values":[10,20,30,40,50,60,70,80]},
                {"id":"b","op":"constant","shape":[1,4,1,2],"values":[80,70,60,50,40,30,20,10]},
                {"id":"w","op":"mul","inputs":["s","a"]},
                {"id":"v","op":"mul","inputs":["u","b"]},
                {"id":"z","op":"sum","inputs":["w"]},
                {"id":"q","op":"sum","inputs":["v"]},
                {"id":"loss","op":"add","inputs":["z","q"]}],
       "outputs":["s","u","z","q","loss"],"gradients":{"loss":"loss","wrt":["x","s"]}})");
    auto r=tensor_graph_request(opts,request);
    check(r["outputs"][0],"s",Json::array({1,1,2,4}),Json::array({1,3,2,4,5,7,6,8}));
    check(r["outputs"][1],"u",Json::array({1,4,1,2}),Json::array({1,2,3,4,5,6,7,8}));
    check(r["outputs"][2],"z",Json::array(),Json::array({2020}));
    check(r["outputs"][3],"q",Json::array(),Json::array({1200}));
    check(r["outputs"][4],"loss",Json::array(),Json::array({3220}));
    check(r["gradients"]["values"][0],"x",Json::array({1,4,1,2}),Json::array({90,100,80,90,90,100,80,90}));
    check(r["gradients"]["values"][1],"s",Json::array({1,1,2,4}),Json::array({90,80,100,90,90,80,100,90}));
    const auto empty=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","shape":[0,4,1,2],"values":[]},
                {"id":"s","op":"pixel_shuffle","inputs":["x"],"scale":2},
                {"id":"u","op":"pixel_unshuffle","inputs":["s"],"scale":2},
                {"id":"loss","op":"sum","inputs":["u"]}],
       "outputs":["s","u","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    auto e=tensor_graph_request(opts,empty);
    check(e["outputs"][0],"s",Json::array({0,1,2,4}),Json::array());
    check(e["outputs"][1],"u",Json::array({0,4,1,2}),Json::array());
    check(e["outputs"][2],"loss",Json::array(),Json::array({0}));
    check(e["gradients"]["values"][0],"x",Json::array({0,4,1,2}),Json::array());
    auto reject=[&](const Options& opt,const Json& req,const char* code,const char* message) {
        bool caught=false;
        try {(void)tensor_graph_request(opt,req);}
        catch(const internal::Failure& e){if (e.code!=code || string(e.what())!=message) std::cerr << "expected " << code << ": " << message << "; got " << e.code << ": " << e.what() << "\n";assert(e.code==code && string(e.what())==message);caught=true;}
        assert(caught);
    };
    for(int i:{1,2}) {
        const auto kind=request["nodes"][i]["op"].get<std::string>();
        auto bad=request;bad["nodes"][i].erase("scale");
        reject(opts,bad,"tensor-input",(kind+" requires scale").c_str());
        for(auto value:{Json(-1),Json(1.5),Json(true),Json("2"),Json(nullptr),Json(1048577)}) {
            bad=request;bad["nodes"][i]["scale"]=value;
            reject(opts,bad,"tensor-input","expected a bounded nonnegative integer");
        }
        bad=request;bad["nodes"][i]["scale"]=0;
        reject(opts,bad,"tensor-input","pixel scale must be positive");
        for(const auto* option:{"axis","keepDims","epsilon"}) {
            bad=request;bad["nodes"][i][option]=0;
            reject(opts,bad,"tensor-input",(kind+" uses NCHW layout without axis, keepDims or epsilon").c_str());
        }
        bad=request;bad["nodes"][i]["inputs"]=Json::array({"x","x"});
        reject(opts,bad,"tensor-input","incorrect graph operation input count");
        Options ggml=opts;ggml.tensor_backend="ggml";
        bad=request;bad["nodes"][1]["op"]=kind;
        reject(ggml,bad,"tensor-backend",(kind+" graph operation requires the CPU backend").c_str());
    }
    auto bad=request;bad["nodes"][0]["shape"]=Json::array({8});
    reject(opts,bad,"tensor-graph","pixel rearrangement requires NCHW rank 4");
    bad=request;bad["nodes"][0]["dtype"]="u8";
    reject(opts,bad,"tensor-graph","Graph operations require f32");
    bad=request;bad["nodes"][1]["scale"]=3;
    reject(opts,bad,"tensor-graph","input channels must be divisible by scale squared");
    bad=request;bad["nodes"][2]["scale"]=3;
    reject(opts,bad,"tensor-graph","input spatial dimensions must be divisible by scale");
}
