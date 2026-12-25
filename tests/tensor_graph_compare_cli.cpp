// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
using namespace cx;
int main() {
    Options opts; opts.tensor_backend="cpu";
    const auto request=Json::parse(R"({
        "nodes":[{"id":"x","op":"input","value":[[2],[4]]},
                 {"id":"y","op":"input","dtype":"f32","value":[[1,2,3]]},
                 {"id":"yes","op":"input","value":[[10,20,30]]},
                 {"id":"no","op":"input","value":5},
                 {"id":"eq","op":"eq","inputs":["x","y"]},
                 {"id":"ne","op":"ne","inputs":["x","y"]},
                 {"id":"lt","op":"lt","inputs":["x","y"]},
                 {"id":"le","op":"le","inputs":["x","y"]},
                 {"id":"gt","op":"gt","inputs":["x","y"]},
                 {"id":"ge","op":"ge","inputs":["x","y"]},
                 {"id":"out","op":"where","inputs":["lt","yes","no"]},
                 {"id":"weights","op":"constant","shape":[2,3],"values":[1,2,3,4,5,6]},
                 {"id":"weighted","op":"mul","inputs":["out","weights"]},
                 {"id":"loss","op":"sum","inputs":["weighted"]}],
        "outputs":["eq","ne","lt","le","gt","ge","out","loss","x"],
        "gradients":{"loss":"loss","wrt":["x","y","yes","no"]}})");
    const auto result=tensor_graph_request(opts,request);
    const auto& out=result["outputs"];
    const auto names=Json::array({"eq","ne","lt","le","gt","ge"});
    const auto expected=Json::array({
        Json::array({0,1,0,0,0,0}),Json::array({1,0,1,1,1,1}),
        Json::array({0,0,1,0,0,0}),Json::array({0,1,1,0,0,0}),
        Json::array({1,0,0,1,1,1}),Json::array({1,1,0,1,1,1})});
    for(std::size_t i=0;i<names.size();++i) {
        assert(out[i]["id"]==names[i] && out[i]["dtype"]=="u8" &&
            out[i]["shape"]==Json::array({2,3}) && out[i]["values"]==expected[i]);
        for (const auto& element:out[i]["values"]) assert(element.is_number_unsigned());
    }
    assert(out[6]["dtype"]=="f32" && out[6]["shape"]==Json::array({2,3}) && out[6]["values"]==Json::array({5,5,30,5,5,5}));
    assert(out[7]["dtype"]=="f32" && out[7]["shape"]==Json::array() && out[7]["values"]==Json::array({180}));
    assert(out[8]["dtype"]=="f32" && out[8]["shape"]==Json::array({2,1}) && out[8]["values"]==Json::array({2,4}));
    const auto& g=result["gradients"]["values"];
    assert(g[0]["dtype"]=="f32" && g[0]["shape"]==Json::array({2,1}) && g[0]["values"]==Json::array({0,0}));
    assert(g[1]["dtype"]=="f32" && g[1]["values"]==Json::array({0,0,0}));
    assert(g[2]["dtype"]=="f32" && g[2]["values"]==Json::array({0,0,3}));
    assert(g[3]["dtype"]=="f32" && g[3]["shape"]==Json::array() && g[3]["values"]==Json::array({18}));
    const auto empty=Json::parse(R"({"nodes":[{"id":"a","op":"input","shape":[0,3],"values":[]},
           {"id":"b","op":"constant","value":2},{"id":"m","op":"eq","inputs":["a","b"]}],"outputs":["m"]})");
    const auto e=tensor_graph_request(opts,empty)["outputs"][0];
    assert(e["dtype"]=="u8" && e["shape"]==Json::array({0,3}) && e["values"]==Json::array());
    auto reject=[&](const Options& opt,const Json& req,const char* code,const char* message) {
        bool caught=false;
        try {(void)tensor_graph_request(opt,req);}
        catch(const internal::Failure& e){assert(e.code==code && string(e.what())==message);caught=true;}
        assert(caught);
    };
    auto bad=request; bad["nodes"][4]["inputs"]=Json::array({"x"});
    reject(opts,bad,"tensor-input","incorrect graph operation input count");
    bad=request;bad["nodes"][1]["dtype"]="u8";bad["nodes"][1].erase("value");
    bad["nodes"][1]["shape"]=Json::array({1,3});bad["nodes"][1]["values"]=Json::array({1,2,3});
    reject(opts,bad,"tensor-graph","Graph operations require f32");
    bad=request;bad["nodes"][0]["value"]=Json::array({1,2});
    reject(opts,bad,"tensor-graph","shapes cannot broadcast");
    bad=request;bad["gradients"]["wrt"]=Json::array({"lt"});
    reject(opts,bad,"tensor-graph","Gradients require f32 nodes");
    bad=request;bad["gradients"]["loss"]="lt";
    reject(opts,bad,"tensor-graph","Loss must be a scalar f32 node");
    Options ggml=opts;ggml.tensor_backend="ggml";
    reject(ggml,empty,"tensor-backend","u8 graph tensors require the CPU backend");
}
