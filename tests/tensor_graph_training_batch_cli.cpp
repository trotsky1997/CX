// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace cx;
void check(const Json& t,const char* id,Json shape,std::initializer_list<double> values) {
    assert(t["id"]==id && t["dtype"]=="f32" && t["shape"]==shape && t["values"].size()==values.size());
    std::size_t i=0;for(double v:values)assert(std::abs(t["values"][i++].get<double>()-v)<1e-5);
}
int main() {
    Options opts;opts.tensor_backend="cpu";
    const auto request=Json::parse(R"({
       "nodes":[{"id":"table","op":"input","shape":[4,4],"values":[0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0]},
                {"id":"logits","op":"training_batch_embedding","inputs":["table"],"trainingBatch":{"sequences":[[1,0,2,3],[0,1]],"vocabSize":4,"padId":0,"ignoreLabel":99}},
                {"id":"ce","op":"training_batch_cross_entropy","inputs":["logits"],"trainingBatch":{"sequences":[[1,0,2,3],[0,1]],"vocabSize":4,"padId":0,"ignoreLabel":99}},
                {"id":"seed","op":"constant","value":-2},
                {"id":"loss","op":"mul","inputs":["ce","seed"]}],
       "outputs":["logits","ce","loss"],"gradients":{"loss":"loss","wrt":["table"]}})");
    auto r=tensor_graph_request(opts,request);
    assert(r["outputs"][0]["shape"]==Json::array({2,3,4}) && r["outputs"][0]["values"]==Json(std::vector<int>(24,0)));
    check(r["outputs"][1],"ce",Json::array(),{std::log(4.)});check(r["outputs"][2],"loss",Json::array(),{-2*std::log(4.)});
    check(r["gradients"]["values"][0],"table",Json::array({4,4}),{-.25,.25,.25,-.25,.375,-.125,-.125,-.125,-.125,-.125,-.125,.375,0,0,0,0});
    auto tokens=request;tokens["nodes"][0]["values"]=Json::array({1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16});tokens["outputs"]=Json::array({"logits"});tokens["nodes"].erase(tokens["nodes"].begin()+2,tokens["nodes"].end());tokens.erase("gradients");
    r=tensor_graph_request(opts,tokens);
    check(r["outputs"][0],"logits",Json::array({2,3,4}),{5,6,7,8,1,2,3,4,9,10,11,12,1,2,3,4,1,2,3,4,1,2,3,4});
    auto ignored=request;ignored["nodes"][2]["ignoredId"]=0;
    r=tensor_graph_request(opts,ignored);
    check(r["gradients"]["values"][0],"table",Json::array({4,4}),{-1./3,1./3,1./3,-1./3,0,0,0,0,-1./6,-1./6,-1./6,.5,0,0,0,0});
    const auto empty=Json::parse(R"({
       "nodes":[{"id":"table","op":"input","shape":[2,2],"values":[1,2,3,4]},
                {"id":"logits","op":"training_batch_embedding","inputs":["table"],"trainingBatch":{"sequences":[],"vocabSize":2}},
                {"id":"loss","op":"training_batch_cross_entropy","inputs":["logits"],"trainingBatch":{"sequences":[],"vocabSize":2},"emptyPolicy":"zero"}],
       "outputs":["logits","loss"],"gradients":{"loss":"loss","wrt":["table"]}})");
    r=tensor_graph_request(opts,empty);
    check(r["outputs"][0],"logits",Json::array({0,0,2}),{});check(r["outputs"][1],"loss",Json::array(),{0});
    check(r["gradients"]["values"][0],"table",Json::array({2,2}),{0,0,0,0});
    auto reject=[&](const Options& opt,const Json& req,const char* code,const char* message){
        bool caught=false;try{(void)tensor_graph_request(opt,req);}
        catch(const internal::Failure& e){if(e.code!=code || string(e.what())!=message)std::cerr<<e.code<<": "<<e.what()<<"; expected "<<message<<"\n";assert(e.code==code && string(e.what())==message);caught=true;}assert(caught);
    };
    auto bad=empty;bad["nodes"][2].erase("emptyPolicy");reject(opts,bad,"tensor-graph","Cross entropy has no active labels");
    for(int i:{1,2}) {
        const auto kind=request["nodes"][i]["op"].get<string>();
        bad=request;bad["nodes"][i].erase("trainingBatch");reject(opts,bad,"tensor-input",(kind+" requires trainingBatch").c_str());
        bad=request;bad["nodes"][i]["inputs"].push_back("table");reject(opts,bad,"tensor-input","incorrect graph operation input count");
        bad=request;bad["nodes"][i]["trainingBatch"]["window"]=1;reject(opts,bad,"tensor-input","trainingBatch window is only supported for Transformer attention");
        bad=request;bad["nodes"][i]["trainingBatch"]["sequences"][0][0]=-1;reject(opts,bad,"tensor-input","expected a bounded nonnegative integer");
        for(auto field:{"axis","keepDims","epsilon","smoothing","paddingIdx","indices","indicesShape"}) {
            bad=request;bad["nodes"][i][field]=0;reject(opts,bad,"tensor-input",(kind+" uses owning TrainingBatch metadata without axis, keepDims, epsilon, smoothing, paddingIdx or explicit indices").c_str());
        }
    }
    bad=request;bad["nodes"][1]["ignoredId"]=0;reject(opts,bad,"tensor-input","training_batch_embedding does not accept ignoredId or emptyPolicy");
    bad=request;bad["nodes"][2]["ignoredId"]=-1;reject(opts,bad,"tensor-input","expected a bounded nonnegative integer");
    bad=request;bad["nodes"][2]["emptyPolicy"]="skip";reject(opts,bad,"tensor-input","emptyPolicy must be error or zero");
    bad=request;bad["nodes"][2]["trainingBatch"]["sequences"]=Json::array({Json::array({1,0,2,3})});reject(opts,bad,"tensor-graph","Logits and training batch differ");
    bad=request;bad["nodes"][1]["trainingBatch"]["vocabSize"]=6;bad["nodes"][1]["trainingBatch"]["sequences"][0][0]=5;reject(opts,bad,"tensor-graph","token index is outside the embedding table");
    bad=request;bad["nodes"][2]["trainingBatch"]["vocabSize"]=6;bad["nodes"][2]["trainingBatch"]["sequences"][0][1]=5;reject(opts,bad,"tensor-graph","Sequence label is outside classes");
    Options ggml=opts;ggml.tensor_backend="ggml";reject(ggml,request,"tensor-backend","training_batch_embedding graph operation requires the CPU backend");
    bad=request;bad["nodes"][1]["op"]="constant";bad["nodes"][1].erase("trainingBatch");bad["nodes"][1].erase("inputs");bad["nodes"][1]["shape"]=Json::array({2,3,4});bad["nodes"][1]["values"]=std::vector<int>(24,0);
    reject(ggml,bad,"tensor-backend","training_batch_cross_entropy graph operation requires the CPU backend");
}
