// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
#include <limits>
using namespace cx;
int main() {
    Options opts; opts.tensor_backend="cpu";
    const auto request=Json::parse(R"({
        "nodes":[{"id":"x","op":"input","value":[[0,1,-1],[4,0,2]]},
                 {"id":"d","op":"input","dtype":"f32","value":[[0,0,0],[2,1,1]]},
                 {"id":"v","op":"div","inputs":["x","d"]},
                 {"id":"finite","op":"isfinite","inputs":["v"]},
                 {"id":"nan","op":"isnan","inputs":["v"]},
                 {"id":"yes","op":"input","value":[[10,20,30]]},
                 {"id":"no","op":"input","value":7},
                 {"id":"out","op":"where","inputs":["finite","yes","no"]},
                 {"id":"eq","op":"eq","inputs":["out","no"]},
                 {"id":"weights","op":"constant","shape":[2,3],"values":[1,2,3,4,5,6]},
                 {"id":"weighted","op":"mul","inputs":["out","weights"]},
                 {"id":"loss","op":"sum","inputs":["weighted"]}],
        "outputs":["finite","nan","out","eq","v","loss","x"],
        "gradients":{"loss":"loss","wrt":["x","d","yes","no"]}})");
    const auto report=tensor_graph_request(opts,request);
    const auto& o=report["outputs"];
    auto mask=[&](std::size_t i,const char* id,Json values) {
        assert(o[i]["id"]==id && o[i]["dtype"]=="u8" && o[i]["shape"]==Json::array({2,3}) && o[i]["values"]==values);
        for(const auto& e:o[i]["values"]) assert(e.is_number_unsigned());
    };
    mask(0,"finite",Json::array({0,0,0,1,1,1}));
    mask(1,"nan",Json::array({1,0,0,0,0,0}));
    mask(3,"eq",Json::array({1,1,1,0,0,0}));
    assert(o[2]["dtype"]=="f32" && o[2]["values"]==Json::array({7,7,7,10,20,30}));
    assert(o[4]["dtype"]=="f32" && o[4]["values"]==Json::array({nullptr,nullptr,nullptr,2,0,2}));
    assert(o[5]["dtype"]=="f32" && o[5]["shape"]==Json::array() && o[5]["values"]==Json::array({362}));
    assert(o[6]["dtype"]=="f32" && o[6]["shape"]==Json::array({2,3}) && o[6]["values"]==Json::array({0,1,-1,4,0,2}));
    const auto& g=report["gradients"]["values"];
    for(std::size_t i=0;i<2;++i)
        assert(g[i]["dtype"]=="f32" && g[i]["shape"]==Json::array({2,3}) && g[i]["values"]==Json::array({0,0,0,0,0,0}));
    assert(g[2]["dtype"]=="f32" && g[2]["shape"]==Json::array({1,3}) && g[2]["values"]==Json::array({4,5,6}));
    assert(g[3]["dtype"]=="f32" && g[3]["shape"]==Json::array() && g[3]["values"]==Json::array({6}));
    const auto edges=Json::parse(R"({"nodes":[{"id":"a","op":"input","shape":[0,3],"values":[]},
        {"id":"b","op":"constant","value":2},{"id":"m","op":"isfinite","inputs":["a"]},
        {"id":"n","op":"isnan","inputs":["b"]}],"outputs":["m","n"]})");
    const auto e=tensor_graph_request(opts,edges)["outputs"];
    assert(e[0]["dtype"]=="u8" && e[0]["shape"]==Json::array({0,3}) && e[0]["values"]==Json::array());
    assert(e[1]["dtype"]=="u8" && e[1]["shape"]==Json::array() && e[1]["values"]==Json::array({0}));
    auto reject=[&](const Options& opt,const Json& req,const char* code,const char* message) {
        bool caught=false;
        try {(void)tensor_graph_request(opt,req);}
        catch(const internal::Failure& e){assert(e.code==code && string(e.what())==message);caught=true;}
        assert(caught);
    };
    auto bad=request;bad["nodes"][3]["inputs"]=Json::array({"v","x"});
    reject(opts,bad,"tensor-input","incorrect graph operation input count");
    bad=request;bad["nodes"][4]["inputs"]=Json::array({"finite"});
    reject(opts,bad,"tensor-graph","Graph operations require f32");
    bad=request;bad["nodes"][0]["value"][0][0]=nullptr;
    reject(opts,bad,"tensor-input","tensor elements must be numbers");
    bad=request;bad["nodes"][0]["value"][0][0]=std::numeric_limits<double>::infinity();
    reject(opts,bad,"tensor-input","tensor element is outside finite F32");
    bad=request;bad["gradients"]["wrt"]=Json::array({"finite"});
    reject(opts,bad,"tensor-graph","Gradients require f32 nodes");
    Options ggml=opts;ggml.tensor_backend="ggml";
    reject(ggml,edges,"tensor-backend","u8 graph tensors require the CPU backend");
}
