// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
#include <limits>
#include <iostream>
using namespace cx;
void check(const Json& t,const char* id,Json shape,Json values) {
    assert(t["id"]==id && t["dtype"]=="f32" && t["shape"]==shape && t["values"]==values);
}
int main() {
    Options opts;opts.tensor_backend="cpu";
    const auto request=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","value":[[10,20,30],[40,50,60]]},
                {"id":"u","op":"input","value":[[8,2],[4,6]]},
                {"id":"with","op":"scatter_mean","inputs":["x","u"],"axis":1,"indices":[1,1]},
                {"id":"without","op":"scatter_mean","inputs":["x","u"],"axis":1,"indices":[1,1],"includeBase":false},
                {"id":"seed","op":"constant","shape":[2,3],"values":[1,3,5,7,9,11]},
                {"id":"a","op":"mul","inputs":["with","seed"]},
                {"id":"b","op":"mul","inputs":["without","seed"]},
                {"id":"c","op":"sum","inputs":["a"]},
                {"id":"d","op":"sum","inputs":["b"]},
                {"id":"loss","op":"add","inputs":["c","d"]}],
       "outputs":["with","without","c","d","loss"],"gradients":{"loss":"loss","wrt":["x","u"]}})");
    auto r=tensor_graph_request(opts,request);
    check(r["outputs"][0],"with",Json::array({2,3}),Json::array({10,10,30,40,20,60}));
    check(r["outputs"][1],"without",Json::array({2,3}),Json::array({0,5,0,0,5,0}));
    check(r["outputs"][2],"c",Json::array(),Json::array({1310}));
    check(r["outputs"][3],"d",Json::array(),Json::array({60}));
    check(r["outputs"][4],"loss",Json::array(),Json::array({1370}));
    check(r["gradients"]["values"][0],"x",Json::array({2,3}),Json::array({1,1,5,7,3,11}));
    check(r["gradients"]["values"][1],"u",Json::array({2,2}),Json::array({2.5,2.5,7.5,7.5}));
    const auto empty=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","value":[[10,20,30],[40,50,60]]},
                {"id":"u","op":"input","shape":[2,0],"values":[]},
                {"id":"with","op":"scatter_mean","inputs":["x","u"],"axis":1,"indices":[],"includeBase":true},
                {"id":"without","op":"scatter_mean","inputs":["x","u"],"axis":1,"indices":[],"includeBase":false},
                {"id":"a","op":"add","inputs":["with","without"]},
                {"id":"loss","op":"sum","inputs":["a"]}],
       "outputs":["with","without","loss"],"gradients":{"loss":"loss","wrt":["x","u"]}})");
    auto e=tensor_graph_request(opts,empty);
    check(e["outputs"][0],"with",Json::array({2,3}),Json::array({10,20,30,40,50,60}));
    check(e["outputs"][1],"without",Json::array({2,3}),Json::array({0,0,0,0,0,0}));
    check(e["outputs"][2],"loss",Json::array(),Json::array({210}));
    check(e["gradients"]["values"][0],"x",Json::array({2,3}),Json::array({1,1,1,1,1,1}));
    check(e["gradients"]["values"][1],"u",Json::array({2,0}),Json::array());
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
    auto bad=request;bad["nodes"][2]["inputs"]=Json::array({"x"});
    reject(opts,bad,"tensor-input","incorrect graph operation input count");
    for(const auto* control:{"axis","indices"}) {
        bad=request;bad["nodes"][2].erase(control);
        reject(opts,bad,"tensor-input","scatter_mean requires axis and indices");
    }
    bad=request;bad["nodes"][2]["indicesShape"]=Json::array({2});
    reject(opts,bad,"tensor-input","scatter_mean does not accept indicesShape");
    bad=request;bad["nodes"][2]["indices"]=1;
    reject(opts,bad,"tensor-input","indices must be a bounded array");
    for(const auto& value:{Json(1.5),Json("1"),Json(true),Json((std::numeric_limits<std::uint64_t>::max)())}) {
        bad=request;bad["nodes"][2]["indices"]=Json::array({1,value});
        reject(opts,bad,"tensor-input","indices must contain signed 64-bit integers");
    }
    for(int index:{-1,3}) {
        bad=request;bad["nodes"][2]["indices"]=Json::array({1,index});
        reject(opts,bad,"tensor-graph","Graph scatter_mean index outside axis extent");
    }
    bad=request;bad["nodes"][2]["indices"]=Json::array({1});
    reject(opts,bad,"tensor-graph","Graph scatter_mean updates shape differs");
    bad=request;bad["nodes"][2]["axis"]=2;
    reject(opts,bad,"tensor-graph","Graph scatter_mean requires a valid explicit axis");
    bad=request;bad["nodes"][1]["dtype"]="u8";
    reject(opts,bad,"tensor-input","u8 graph tensor requires explicit shape");
    bad["nodes"][1].erase("value");
    bad["nodes"][1]["shape"]=Json::array({2,2});
    bad["nodes"][1]["values"]=Json::array({8,2,4,6});
    reject(opts,bad,"tensor-graph","Graph scatter_mean requires f32 updates");
    for(auto value:{Json(0),Json("false"),Json(nullptr)}) {
        bad=request;bad["nodes"][2]["includeBase"]=value;
        reject(opts,bad,"tensor-input","includeBase must be a boolean");
    }
    for(const auto* option:{"keepDims","epsilon"}) {
        bad=request;bad["nodes"][2][option]=0;
        reject(opts,bad,"tensor-input","scatter_mean preserves base shape without keepDims or epsilon");
    }
    Options ggml=opts;ggml.tensor_backend="ggml";
    reject(ggml,request,"tensor-backend","scatter_mean graph operation requires the CPU backend");
}
