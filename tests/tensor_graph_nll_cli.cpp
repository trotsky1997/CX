// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace cx;
void check(const Json& t,const char* id,Json shape,std::initializer_list<double> values) {
    assert(t["id"]==id && t["dtype"]=="f32" && t["shape"]==shape && t["values"].size()==values.size());
    std::size_t i=0;
    for(double v:values) assert(std::abs(t["values"][i++].get<double>()-v)<1e-6);
}
int main() {
    Options opts;opts.tensor_backend="cpu";
    const auto request=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","value":[[-1,-2,-3],[-4,-5,-6],[-4,-2,-1]]},
                {"id":"nll","op":"negative_log_likelihood","inputs":["x"],"labels":[1,99,0],"ignoredId":99},
                {"id":"seed","op":"constant","value":2},
                {"id":"loss","op":"mul","inputs":["nll","seed"]}],
       "outputs":["nll","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    auto r=tensor_graph_request(opts,request);
    check(r["outputs"][0],"nll",Json::array(),{3});check(r["outputs"][1],"loss",Json::array(),{6});
    check(r["gradients"]["values"][0],"x",Json::array({3,3}),{0,-1,0,0,0,0,-1,0,0});
    auto zero=request;zero["nodes"][1]["labels"]=Json::array({99,99,99});
    zero["nodes"][1]["emptyPolicy"]="zero";
    auto z=tensor_graph_request(opts,zero);
    check(z["outputs"][0],"nll",Json::array(),{0});check(z["outputs"][1],"loss",Json::array(),{0});
    check(z["gradients"]["values"][0],"x",Json::array({3,3}),{0,0,0,0,0,0,0,0,0});
    const auto composed=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","value":[[0,0,0],[0,0,0]]},
                {"id":"lp","op":"log_softmax","inputs":["x"]},
                {"id":"nll","op":"negative_log_likelihood","inputs":["lp"],"labels":[2,99],"ignoredId":99},
                {"id":"seed","op":"constant","value":2},
                {"id":"loss","op":"mul","inputs":["nll","seed"]}],
       "outputs":["nll","loss"],"gradients":{"loss":"loss","wrt":["x","lp"]}})");
    auto c=tensor_graph_request(opts,composed);
    check(c["outputs"][0],"nll",Json::array(),{std::log(3.0)});
    check(c["outputs"][1],"loss",Json::array(),{2*std::log(3.0)});
    check(c["gradients"]["values"][0],"x",Json::array({2,3}),{2.0/3,2.0/3,-4.0/3,0,0,0});
    check(c["gradients"]["values"][1],"lp",Json::array({2,3}),{0,0,-2,0,0,0});
    const auto nonfinite=Json::parse(R"({
       "nodes":[{"id":"n","op":"input","value":[[0,-1,1],[0,1,-1],[-4,0,0]]},
                {"id":"d","op":"constant","value":[[0,0,0],[0,0,0],[1,1,0]]},
                {"id":"x","op":"div","inputs":["n","d"]},
                {"id":"nll","op":"negative_log_likelihood","inputs":["x"],"labels":[1,99,0],"ignoredId":99},
                {"id":"one","op":"constant","value":1},
                {"id":"zero","op":"constant","value":0},
                {"id":"seed","op":"div","inputs":["one","zero"]},
                {"id":"loss","op":"mul","inputs":["nll","seed"]}],
       "outputs":["nll","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    auto nf=tensor_graph_request(opts,nonfinite);
    assert(nf["outputs"][0]["values"]==Json::array({nullptr}) && nf["outputs"][1]["values"]==Json::array({nullptr}));
    assert(nf["gradients"]["values"][0]["shape"]==Json::array({3,3}) &&
        nf["gradients"]["values"][0]["values"]==Json::array({0,nullptr,0,0,0,0,nullptr,0,0}));
    const auto empty=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","shape":[0,3],"values":[]},
                {"id":"loss","op":"negative_log_likelihood","inputs":["x"],"labels":[],"emptyPolicy":"zero"}],
       "outputs":["loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    auto e=tensor_graph_request(opts,empty);
    check(e["outputs"][0],"loss",Json::array(),{0});
    check(e["gradients"]["values"][0],"x",Json::array({0,3}),{});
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
    auto bad=request;bad["nodes"][1].erase("labels");
    reject(opts,bad,"tensor-input","NLL labels must be a bounded array");
    bad=request;bad["nodes"][1]["labels"]=0;
    reject(opts,bad,"tensor-input","NLL labels must be a bounded array");
    for(const auto* field:{"labels","ignoredId"}) {
        for(auto value:{Json(-1),Json(1.5),Json(true),Json("2"),Json(nullptr),Json(1048577)}) {
            bad=request;
            if(string(field)=="labels")bad["nodes"][1][field][0]=value;
            else bad["nodes"][1][field]=value;
            reject(opts,bad,"tensor-input","expected a bounded nonnegative integer");
        }
    }
    bad=request;bad["nodes"][1]["labels"]=Json::array({0,1});
    reject(opts,bad,"tensor-graph","Label count must equal the number of rows");
    bad=request;bad["nodes"][1]["labels"][0]=3;
    reject(opts,bad,"tensor-graph","Label ID is outside the class dimension");
    bad=request;bad["nodes"][0]["value"]=Json::array({-1,-2,-3});
    reject(opts,bad,"tensor-graph","Negative log likelihood input must have rank two");
    bad=request;bad["nodes"][0].erase("value");bad["nodes"][0]["dtype"]="u8";
    bad["nodes"][0]["shape"]=Json::array({3,3});bad["nodes"][0]["values"]=Json::array({0,1,2,3,4,5,6,7,8});
    reject(opts,bad,"tensor-graph","Graph operations require f32");
    bad=request;bad["nodes"][1]["inputs"]=Json::array({"x","x"});
    reject(opts,bad,"tensor-input","incorrect graph operation input count");
    for(auto value:{Json("ignore"),Json(false),Json(nullptr)}) {
        bad=request;bad["nodes"][1]["emptyPolicy"]=value;
        reject(opts,bad,"tensor-input","emptyPolicy must be error or zero");
    }
    for(const auto* field:{"axis","keepDims","epsilon","smoothing"}) {
        bad=request;bad["nodes"][1][field]=0;
        reject(opts,bad,"tensor-input","negative_log_likelihood uses rank-two log probabilities without axis, keepDims, epsilon or smoothing");
    }
    bad=zero;bad["nodes"][1].erase("emptyPolicy");
    reject(opts,bad,"tensor-graph","Negative log likelihood has no included rows");
    Options ggml=opts;ggml.tensor_backend="ggml";
    reject(ggml,request,"tensor-backend","negative_log_likelihood graph operation requires the CPU backend");
}
