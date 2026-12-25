// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
#include <iostream>
#include <limits>
using namespace cx;
void check(const Json& t,const char* id,Json shape,Json values) {
    assert(t["id"]==id && t["dtype"]=="f32" && t["shape"]==shape && t["values"]==values);
}
int main() {
    Options opts;opts.tensor_backend="cpu";
    const auto request=Json::parse(R"({
       "nodes":[{"id":"table","op":"input","value":[[1,2],[3,4],[5,6],[7,8]]},
                {"id":"r","op":"embedding","inputs":["table"],"indices":[2,1,2,0],"indicesShape":[2,2]},
                {"id":"p","op":"embedding","inputs":["table"],"indices":[2,1,2,0],"indicesShape":[2,2],"paddingIdx":2},
                {"id":"seed","op":"constant","shape":[2,2,2],"values":[1,2,3,4,5,6,7,8]},
                {"id":"a","op":"mul","inputs":["r","seed"]},
                {"id":"b","op":"mul","inputs":["p","seed"]},
                {"id":"c","op":"sum","inputs":["a"]},
                {"id":"d","op":"sum","inputs":["b"]},
                {"id":"loss","op":"add","inputs":["c","d"]}],
       "outputs":["r","p","c","d","loss"],"gradients":{"loss":"loss","wrt":["table"]}})");
    auto r=tensor_graph_request(opts,request);
    check(r["outputs"][0],"r",Json::array({2,2,2}),Json::array({5,6,3,4,5,6,1,2}));
    check(r["outputs"][1],"p",Json::array({2,2,2}),Json::array({5,6,3,4,5,6,1,2}));
    check(r["outputs"][2],"c",Json::array(),Json::array({126}));
    check(r["outputs"][3],"d",Json::array(),Json::array({126}));
    check(r["outputs"][4],"loss",Json::array(),Json::array({252}));
    check(r["gradients"]["values"][0],"table",Json::array({4,2}),Json::array({14,16,6,8,6,8,0,0}));
    const auto empty=Json::parse(R"({
       "nodes":[{"id":"table","op":"input","value":[[1,2],[3,4],[5,6],[7,8]]},
                {"id":"single","op":"embedding","inputs":["table"],"indices":[3],"indicesShape":[]},
                {"id":"empty","op":"embedding","inputs":["table"],"indices":[],"indicesShape":[0,2]},
                {"id":"a","op":"sum","inputs":["single"]},
                {"id":"b","op":"sum","inputs":["empty"]},
                {"id":"loss","op":"add","inputs":["a","b"]}],
       "outputs":["single","empty","loss"],"gradients":{"loss":"loss","wrt":["table"]}})");
    auto e=tensor_graph_request(opts,empty);
    check(e["outputs"][0],"single",Json::array({2}),Json::array({7,8}));
    check(e["outputs"][1],"empty",Json::array({0,2,2}),Json::array());
    check(e["outputs"][2],"loss",Json::array(),Json::array({15}));
    check(e["gradients"]["values"][0],"table",Json::array({4,2}),Json::array({0,0,0,0,0,0,1,1}));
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
    for(const auto* field:{"indices","indicesShape"}) {
        auto bad=request;bad["nodes"][1].erase(field);
        reject(opts,bad,"tensor-input","embedding requires indices and indicesShape");
    }
    auto bad=request;bad["nodes"][1]["indices"]=1;
    reject(opts,bad,"tensor-input","indices must be a bounded array");
    bad=request;bad["nodes"][1]["indicesShape"]=2;
    reject(opts,bad,"tensor-input","indicesShape must be an array with at most eight dimensions");
    bad=request;bad["nodes"][1]["indicesShape"]=Json::array({4,1,1,1,1,1,1,1});
    reject(opts,bad,"tensor-graph","Embedding index rank exceeds output rank limit");
    bad=request;bad["nodes"][1]["indicesShape"]=Json::array({3});
    reject(opts,bad,"tensor-graph","Embedding index count does not match index shape");
    for(const auto& value:{Json(1.5),Json("1"),Json(true),Json(nullptr),Json((std::numeric_limits<std::uint64_t>::max)())}) {
        bad=request;bad["nodes"][1]["indices"][0]=value;
        reject(opts,bad,"tensor-input","indices must contain signed 64-bit integers");
        bad=request;bad["nodes"][2]["paddingIdx"]=value;
        reject(opts,bad,"tensor-input","indices must contain signed 64-bit integers");
    }
    for(int value:{-1,4}) {
        bad=request;bad["nodes"][1]["indices"][0]=value;
        reject(opts,bad,"tensor-graph","token index is outside the embedding table");
        bad=request;bad["nodes"][2]["paddingIdx"]=value;
        reject(opts,bad,"tensor-graph","padding index is outside the embedding table");
    }
    bad=request;bad["nodes"][0]["value"]=Json::array({1,2,3,4,5,6,7,8});
    reject(opts,bad,"tensor-graph","Embedding table must have rank two");
    bad=request;bad["nodes"][0].erase("value");bad["nodes"][0]["shape"]=Json::array({4,2});
    bad["nodes"][0]["dtype"]="u8";bad["nodes"][0]["values"]=Json::array({1,2,3,4,5,6,7,8});
    reject(opts,bad,"tensor-graph","Graph operations require f32");
    bad=request;bad["nodes"][1]["inputs"]=Json::array({"table","table"});
    reject(opts,bad,"tensor-input","incorrect graph operation input count");
    for(const auto* field:{"axis","keepDims","epsilon"}) {
        bad=request;bad["nodes"][1][field]=0;
        reject(opts,bad,"tensor-input","embedding uses table rows without axis, keepDims or epsilon");
    }
    Options ggml=opts;ggml.tensor_backend="ggml";
    reject(ggml,request,"tensor-backend","embedding graph operation requires the CPU backend");
}
