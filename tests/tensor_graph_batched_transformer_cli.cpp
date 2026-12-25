// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace cx;
int main() {
    Options opts;opts.tensor_backend="cpu";
    const auto request=Json::parse(R"({
       "nodes":[{"id":"x","op":"input","shape":[2,2,2],"values":[0.3,-0.4,0.7,0.2,0.4,0.8,7,-8]},
                {"id":"q","op":"input","value":[[1,0.2],[-0.3,0.8]]},
                {"id":"k","op":"input","value":[[0.5,-0.2],[0.4,0.8]]},
                {"id":"v","op":"input","value":[[0.8,0.4],[0.3,-0.2]]},
                {"id":"o","op":"input","value":[[0.3,-0.5],[0.7,0.1]]},
                {"id":"an","op":"input","value":[1.1,-0.7]},
                {"id":"fn","op":"input","value":[0.8,1.3]},
                {"id":"gate","op":"input","value":[[0.5],[0.4]]},
                {"id":"up","op":"input","value":[[0.3],[-0.4]]},
                {"id":"down","op":"input","value":[[0.1,0.7]]},
                {"id":"num","op":"constant","shape":[2,1,2,2],"values":[0,-1,0,0,0,-1,-1,-1]},
                {"id":"den","op":"constant","shape":[2,1,2,2],"values":[1,0,1,1,1,0,0,0]},
                {"id":"mask","op":"div","inputs":["num","den"]},
                {"id":"y","op":"transformer_block","inputs":["x","q","k","v","o"],"queryHeads":1,"kvHeads":1,"depth":2,"epsilon":0.1,"rotaryDimension":2,"positionOffset":3,
                 "trainingBatch":{"sequences":[[0,1,0],[1,0]],"vocabSize":2,"padId":0,"ignoreLabel":99}},
                {"id":"supervised","op":"constant","dtype":"u8","shape":[2,2],"values":[1,1,1,0]},
                {"id":"loss","op":"masked_sequence_cross_entropy","inputs":["y","supervised"],"labels":[1,0,0,99]}],
       "outputs":["y","loss"],"gradients":{"loss":"loss","wrt":["x","q","k","v","o","an","fn","gate","up","down"]}})");
    auto reject=[&](const Options& opt,const Json& req,const char* code,const char* message){
        bool caught=false;try{(void)tensor_graph_request(opt,req);}
        catch(const internal::Failure& e){if(e.code!=code || string(e.what())!=message)std::cerr<<e.code<<": "<<e.what()<<"; expected "<<message<<"\n";assert(e.code==code && string(e.what())==message);caught=true;}assert(caught);
    };
    for(bool gated:{false,true}) {
        auto q=request;
        if(gated){q["nodes"][13]["op"]="gated_transformer_block";for(auto ref:{"an","fn","gate","up","down"})q["nodes"][13]["inputs"].push_back(ref);}
        for(bool local:{false,true}) {
            auto a=q;if(local)a["nodes"][13]["trainingBatch"]["window"]=1;
            auto actual=tensor_graph_request(opts,a);
            auto explicit_mask=a;
            explicit_mask["nodes"][13].erase("trainingBatch");
            explicit_mask["nodes"][13]["inputs"].push_back("mask");
            explicit_mask["nodes"][13]["causal"]=false;
            if(local){explicit_mask["nodes"][10]["values"][2]=-1;explicit_mask["nodes"][11]["values"][2]=0;}
            auto expected=tensor_graph_request(opts,explicit_mask);
            assert(actual["outputs"]==expected["outputs"] && actual["gradients"]==expected["gradients"]);
            assert(actual["gradients"]["values"][0]["shape"]==Json::array({2,2,2}));
            assert(actual["gradients"]["values"][0]["values"][6]==0 && actual["gradients"]["values"][0]["values"][7]==0);
            if(!gated)assert(actual["outputs"][0]["values"][6]==7 && actual["outputs"][0]["values"][7]==-8);
            a["nodes"][0]["values"][6]=-99;a["nodes"][0]["values"][7]=123;
            auto changed=tensor_graph_request(opts,a);
            for(int i=0;i<6;++i)assert(actual["outputs"][0]["values"][i]==changed["outputs"][0]["values"][i]);
            assert(actual["outputs"][1]==changed["outputs"][1] && actual["gradients"]==changed["gradients"]);
        }
        auto bad=q;bad["nodes"][13]["inputs"].push_back("mask");reject(opts,bad,"tensor-input","trainingBatch cannot be combined with explicit additive mask");
        bad=q;bad["nodes"][13]["trainingBatch"].erase("vocabSize");reject(opts,bad,"tensor-input","trainingBatch requires sequences and vocabSize");
        bad=q;bad["nodes"][13]["trainingBatch"]["window"]=0;reject(opts,bad,"tensor-input","trainingBatch window must be positive");
        bad=q;bad["nodes"][13]["trainingBatch"]["padId"]=2;reject(opts,bad,"tensor-input","trainingBatch vocabulary, padId or ignoreLabel is invalid");
        bad=q;bad["nodes"][13]["trainingBatch"]["ignoreLabel"]=1;reject(opts,bad,"tensor-input","trainingBatch vocabulary, padId or ignoreLabel is invalid");
        bad=q;bad["nodes"][13]["trainingBatch"]["sequences"][0][0]=2;reject(opts,bad,"tensor-input","trainingBatch token is outside vocabulary");
        bad=q;bad["nodes"][13]["trainingBatch"]["sequences"][0][0]=-1;reject(opts,bad,"tensor-input","expected a bounded nonnegative integer");
        bad=q;bad["nodes"][13]["trainingBatch"]["sequences"][0]=1;reject(opts,bad,"tensor-input","trainingBatch sequences must be bounded token arrays");
        bad=q;bad["nodes"][13]["trainingBatch"]["extra"]=1;reject(opts,bad,"tensor-input","unknown trainingBatch field: extra");
        bad=q;bad["nodes"][13]["trainingBatch"]["sequences"]=Json::array({Json::array({0,1,0})});reject(opts,bad,"tensor-graph","Training Transformer input and batch differ");
        bad=q;bad["nodes"][13]["trainingBatch"]["sequences"]=Json::array({std::vector<int>(1026,0)});
        reject(opts,bad,"tensor-input","trainingBatch attention mask exceeds element limit");
        const string kind=q["nodes"][13]["op"];Options ggml=opts;ggml.tensor_backend="ggml";
        // Remove typed U8 node so provider gate is exercised before gradients.
        bad=q;bad["nodes"].erase(bad["nodes"].begin()+14,bad["nodes"].end());bad["outputs"]=Json::array({"y"});bad.erase("gradients");
        reject(ggml,bad,"tensor-backend",(kind+" graph operation requires the CPU backend").c_str());
    }
}
