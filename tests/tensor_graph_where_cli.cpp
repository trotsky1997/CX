// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
#include <limits>
using namespace cx;
int main() {
    Options options;
    options.tensor_backend="cpu";
    const auto request=Json::parse(R"({
      "nodes":[{"id":"mask","op":"input","dtype":"u8","shape":[2,1],"values":[0,255]},
               {"id":"yes","op":"input","dtype":"f32","value":[[10,20,30]]},
               {"id":"no","op":"input","value":5},
               {"id":"out","op":"where","inputs":["mask","yes","no"]},
               {"id":"weights","op":"constant","shape":[2,3],"values":[1,2,3,4,5,6]},
               {"id":"weighted","op":"mul","inputs":["out","weights"]},
               {"id":"loss","op":"sum","inputs":["weighted"]}],
      "outputs":["out","mask","loss"],"gradients":{"loss":"loss","wrt":["yes","no"]}})");
    const auto result=tensor_graph_request(options,request);
    const auto& out=result["outputs"];
    assert(out[0]["dtype"]=="f32" && out[0]["shape"]==Json::array({2,3}) && out[0]["values"]==Json::array({5,5,5,10,20,30}));
    assert(out[1]["dtype"]=="u8" && out[1]["shape"]==Json::array({2,1}) && out[1]["values"]==Json::array({0,255}));
    assert(out[2]["dtype"]=="f32" && out[2]["values"]==Json::array({350}));
    const auto& gradients=result["gradients"]["values"];
    assert(gradients[0]["dtype"]=="f32" && gradients[0]["shape"]==Json::array({1,3}) && gradients[0]["values"]==Json::array({4,5,6}));
    assert(gradients[1]["dtype"]=="f32" && gradients[1]["shape"]==Json::array() && gradients[1]["values"]==Json::array({6}));

    const auto constant=Json::parse(R"({
      "nodes":[{"id":"mask","op":"constant","dtype":"u8","shape":[],"value":1},
               {"id":"empty","op":"input","dtype":"u8","shape":[0,2],"values":[]},
               {"id":"yes","op":"constant","value":7},{"id":"no","op":"constant","value":9},
               {"id":"out","op":"where","inputs":["mask","yes","no"]},
               {"id":"e","op":"where","inputs":["empty","yes","no"]}],
      "outputs":["out","mask","e","empty"]})");
    const auto c=tensor_graph_request(options,constant);
    assert(c["outputs"][0]["dtype"]=="f32" && c["outputs"][0]["values"]==Json::array({7}));
    assert(c["outputs"][1]["dtype"]=="u8" && c["outputs"][1]["shape"]==Json::array() && c["outputs"][1]["values"]==Json::array({1}));
    assert(c["outputs"][2]["dtype"]=="f32" && c["outputs"][2]["shape"]==Json::array({0,2}) && c["outputs"][2]["values"]==Json::array());
    assert(c["outputs"][3]["dtype"]=="u8" && c["outputs"][3]["shape"]==Json::array({0,2}) && c["outputs"][3]["values"]==Json::array());

    auto reject=[&](const Options& opts,const Json& req,const char* code,const char* message){
        bool caught=false;
        try {(void)tensor_graph_request(opts,req);}
        catch(const internal::Failure& error){assert(error.code==code && string(error.what())==message);caught=true;}
        assert(caught);
    };
    for(const auto& value:{Json("i32"),Json(1),Json(nullptr)}) {
        auto bad=request;bad["nodes"][0]["dtype"]=value;
        reject(options,bad,"tensor-input","graph tensor dtype must be f32 or u8");
    }
    auto bad=request;bad["nodes"][0].erase("shape");
    reject(options,bad,"tensor-input","u8 graph tensor requires explicit shape");
    bad=request;bad["nodes"][0]["shape"]=Json::array({1048576,2});
    reject(options,bad,"tensor-input","invalid or oversized tensor shape");
    bad=request;bad["nodes"][0]["values"]=Json::array({1});
    reject(options,bad,"tensor-input","flat values do not match shape");
    for(const auto& value:{Json(-1),Json(256),Json(1.5),Json(true),Json("1"),Json((std::numeric_limits<std::uint64_t>::max)())}) {
        bad=request;bad["nodes"][0]["values"]=Json::array({value,0});
        reject(options,bad,"tensor-input","u8 tensor elements must be integers in [0,255]");
    }
    bad=request;bad["nodes"][0]["dtype"]="f32";
    reject(options,bad,"tensor-graph","Graph where requires u8 mask and f32 branches");
    bad=request;bad["nodes"][1]["dtype"]="u8";bad["nodes"][1]["shape"]=Json::array({1,3});
    bad["nodes"][1].erase("value");bad["nodes"][1]["values"]=Json::array({10,20,30});
    reject(options,bad,"tensor-graph","Graph where requires u8 mask and f32 branches");
    bad=request;bad["gradients"]["wrt"]=Json::array({"mask"});
    reject(options,bad,"tensor-graph","Gradients require f32 nodes");
    bad=request;bad["nodes"][3]["inputs"]=Json::array({"mask","yes"});
    reject(options,bad,"tensor-input","incorrect graph operation input count");
    Options ggml=options;ggml.tensor_backend="ggml";
    reject(ggml,constant,"tensor-backend","u8 graph tensors require the CPU backend");
}
