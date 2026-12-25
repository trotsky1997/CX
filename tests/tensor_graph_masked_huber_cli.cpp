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
       "nodes":[{"id":"p","op":"input","value":[[0.5,100],[-100,5]]},
                {"id":"t","op":"input","dtype":"f32","value":[[0,0],[0,0]]},
                {"id":"m","op":"input","dtype":"u8","shape":[2,2],"values":[1,0,0,1]},
                {"id":"h","op":"masked_huber_loss","inputs":["p","t","m"],"delta":2},
                {"id":"same","op":"masked_huber_loss","inputs":["p","p","m"],"delta":2},
                {"id":"s","op":"constant","value":2},
                {"id":"weighted","op":"mul","inputs":["h","s"]},
                {"id":"loss","op":"add","inputs":["weighted","same"]}],
       "outputs":["h","same","loss","m"],"gradients":{"loss":"loss","wrt":["p","t"]}})");
    auto r=tensor_graph_request(opts,request);
    check(r["outputs"][0],"h",Json::array(),Json::array({4.0625}));
    check(r["outputs"][1],"same",Json::array(),Json::array({0}));
    check(r["outputs"][2],"loss",Json::array(),Json::array({8.125}));
    assert(r["outputs"][3]["dtype"]=="u8" && r["outputs"][3]["shape"]==Json::array({2,2}) && r["outputs"][3]["values"]==Json::array({1,0,0,1}));
    check(r["gradients"]["values"][0],"p",Json::array({2,2}),Json::array({0.5,0,0,2}));
    check(r["gradients"]["values"][1],"t",Json::array({2,2}),Json::array({-0.5,0,0,-2}));
    const auto generated=Json::parse(R"({
       "nodes":[{"id":"p","op":"input","value":[-2,1,3]},
                {"id":"t","op":"input","value":[0,0,1]},
                {"id":"threshold","op":"constant","value":0},
                {"id":"m","op":"gt","inputs":["p","threshold"]},
                {"id":"loss","op":"masked_huber_loss","inputs":["p","t","m"],"emptyPolicy":"error","delta":2},
        {"id":"default_h","op":"masked_huber_loss","inputs":["p","t","m"]}],
       "outputs":["loss","default_h"],"gradients":{"loss":"loss","wrt":["p","t"]}})");
    auto g=tensor_graph_request(opts,generated);
    check(g["outputs"][0],"loss",Json::array(),Json::array({1.25}));
    check(g["outputs"][1],"default_h",Json::array(),Json::array({1}));
    check(g["gradients"]["values"][0],"p",Json::array({3}),Json::array({0,0.5,1}));
    check(g["gradients"]["values"][1],"t",Json::array({3}),Json::array({0,-0.5,-1}));
    auto zero=request;zero["nodes"][2]["values"]=Json::array({0,0,0,0});
    zero["nodes"][3]["emptyPolicy"]="zero";zero["nodes"][4]["emptyPolicy"]="zero";
    auto z=tensor_graph_request(opts,zero);
    check(z["outputs"][0],"h",Json::array(),Json::array({0}));
    check(z["gradients"]["values"][0],"p",Json::array({2,2}),Json::array({0,0,0,0}));
    check(z["gradients"]["values"][1],"t",Json::array({2,2}),Json::array({0,0,0,0}));
    const auto empty=Json::parse(R"({
       "nodes":[{"id":"p","op":"input","shape":[0],"values":[]},{"id":"t","op":"input","shape":[0],"values":[]},
                {"id":"m","op":"input","dtype":"u8","shape":[0],"values":[]},
                {"id":"loss","op":"masked_huber_loss","inputs":["p","t","m"],"emptyPolicy":"zero"}],
       "outputs":["loss"],"gradients":{"loss":"loss","wrt":["p","t"]}})");
    auto e=tensor_graph_request(opts,empty);
    check(e["outputs"][0],"loss",Json::array(),Json::array({0}));
    check(e["gradients"]["values"][0],"p",Json::array({0}),Json::array());
    check(e["gradients"]["values"][1],"t",Json::array({0}),Json::array());
    auto reject=[&](const Options& opt,const Json& req,const char* code,const char* message) {
        bool caught=false;
        try {(void)tensor_graph_request(opt,req);}
        catch(const internal::Failure& e){assert(e.code==code && string(e.what())==message);caught=true;}
        assert(caught);
    };
    auto bad=request;bad["nodes"][2]["dtype"]="f32";
    reject(opts,bad,"tensor-graph","Graph masked Huber requires two f32 operands and a u8 mask");
    bad=request;bad["nodes"][2]["shape"]=Json::array({4});
    reject(opts,bad,"tensor-graph","Graph masked Huber requires equal operand and mask shapes");
    bad=request;bad["nodes"][2]["values"]=Json::array({1,2,0,1});
    reject(opts,bad,"tensor-graph","Masked Huber loss mask entries must be 0 or 1");
    bad=request;bad["nodes"][3]["inputs"]=Json::array({"p","t"});
    reject(opts,bad,"tensor-input","incorrect graph operation input count");
    bad=request;bad["nodes"][2]["values"]=Json::array({0,0,0,0});
    reject(opts,bad,"tensor-graph","Masked Huber loss requires at least one included element");
    for(auto value:{Json("ignore"),Json(1)}) {
        bad=request;bad["nodes"][3]["emptyPolicy"]=value;
        reject(opts,bad,"tensor-input","emptyPolicy must be error or zero");
    }
    for(const auto& opt:{"axis","keepDims","epsilon"}) {
        bad=request;bad["nodes"][3][opt]=0;
        reject(opts,bad,"tensor-input","masked_huber_loss always reduces all elements without axis, keepDims or epsilon");
    }
    for(auto d:{Json(0),Json(-1),Json(1e-100)}) {
        bad=request;bad["nodes"][3]["delta"]=d;
        reject(opts,bad,"tensor-input","Huber delta must be finite and positive");
    }
    for(auto d:{Json("2"),Json(true),Json(nullptr)}) {
        bad=request;bad["nodes"][3]["delta"]=d;
        reject(opts,bad,"tensor-input","tensor elements must be numbers");
    }
    bad=request;bad["nodes"][3]["delta"]=1e100;
    reject(opts,bad,"tensor-input","tensor element is outside finite F32");
    bad=request;bad["gradients"]["wrt"]=Json::array({"m"});
    reject(opts,bad,"tensor-graph","Gradients require f32 nodes");
    bad=request;bad["nodes"][0]["value"][0][0]=1e20;bad["nodes"][3]["delta"]=3.4028234663852886e38;
    reject(opts,bad,"tensor-graph","Masked Huber loss is outside finite F32");
    const auto excluded_nonfinite=Json::parse(R"({
       "nodes":[{"id":"a","op":"input","value":[0,3]},{"id":"d","op":"constant","value":[0,1]},
                {"id":"p","op":"div","inputs":["a","d"]},{"id":"t","op":"input","value":[0,0]},
                {"id":"m","op":"input","dtype":"u8","shape":[2],"values":[0,1]},
                {"id":"loss","op":"masked_huber_loss","inputs":["p","t","m"]}],"outputs":["loss"]})");
    reject(opts,excluded_nonfinite,"tensor-graph","Masked Huber loss rejects nonfinite inputs");
    Options ggml=opts;ggml.tensor_backend="ggml";
    bad=request;bad["nodes"][2]["dtype"]="f32";
    reject(ggml,bad,"tensor-backend","masked_huber_loss graph operation requires the CPU backend");
}
