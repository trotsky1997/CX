// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
#include <limits>
using namespace cx;
int main() {
    Options options;
    options.tensor_backend="cpu";
    const auto request=Json::parse(R"({
      "nodes":[{"id":"base","op":"input","value":[[1,2,3],[4,5,6]]},
               {"id":"updates","op":"input","value":[[1,2,3],[4,5,6]]},
               {"id":"empty","op":"input","shape":[2,0],"values":[]},
               {"id":"out","op":"scatter_add","axis":1,"indices":[2,0,2],"inputs":["base","updates"]},
               {"id":"same","op":"scatter_add","axis":1,"indices":[],"inputs":["base","empty"]},
               {"id":"seed","op":"constant","shape":[2,3],"values":[1,2,3,4,5,6]},
               {"id":"weighted","op":"mul","inputs":["out","seed"]},
               {"id":"loss","op":"sum","inputs":["weighted"]}],
      "outputs":["out","same","loss"],"gradients":{"loss":"loss","wrt":["base","updates","empty"]}})");
    const auto report=tensor_graph_request(options,request);
    assert(report["format"]=="cx-tensor-result/1" && report["backend"]=="cpu");
    const auto& out=report["outputs"];
    assert(out[0]["shape"]==Json::array({2,3}) && out[0]["values"]==Json::array({3,2,7,9,5,16}));
    assert(out[1]["shape"]==Json::array({2,3}) && out[1]["values"]==Json::array({1,2,3,4,5,6}));
    assert(out[2]["shape"]==Json::array() && out[2]["values"]==Json::array({185}));
    const auto& grad=report["gradients"]["values"];
    assert(grad[0]["shape"]==Json::array({2,3}) && grad[0]["values"]==Json::array({1,2,3,4,5,6}));
    assert(grad[1]["shape"]==Json::array({2,3}) && grad[1]["values"]==Json::array({3,1,3,6,4,6}));
    assert(grad[2]["shape"]==Json::array({2,0}) && grad[2]["values"]==Json::array());

    const auto shared=Json::parse(R"({
      "nodes":[{"id":"x","op":"input","value":[[1,2],[3,4]]},
               {"id":"y","op":"scatter_add","axis":1,"indices":[1,1],"inputs":["x","x"]},
               {"id":"seed","op":"constant","shape":[2,2],"values":[1,2,3,4]},
               {"id":"w","op":"mul","inputs":["y","seed"]},{"id":"loss","op":"sum","inputs":["w"]}],
      "outputs":["y","loss"],"gradients":{"loss":"loss","wrt":["x"]}})");
    const auto result=tensor_graph_request(options,shared);
    assert(result["outputs"][0]["values"]==Json::array({1,5,3,11}));
    assert(result["gradients"]["values"][0]["values"]==Json::array({3,4,7,8}));

    auto reject=[&](const Json& req,const char* code,const char* message){
        bool caught=false;
        try {(void)tensor_graph_request(options,req);}
        catch(const internal::Failure& error){assert(error.code==code && string(error.what())==message);caught=true;}
        assert(caught);
    };
    auto bad=request;bad["nodes"][3]["inputs"]=Json::array({"base"});
    reject(bad,"tensor-input","incorrect graph operation input count");
    bad=request;bad["nodes"][3].erase("axis");
    reject(bad,"tensor-input","scatter_add requires axis and indices");
    bad=request;bad["nodes"][3].erase("indices");
    reject(bad,"tensor-input","scatter_add requires axis and indices");
    bad=request;bad["nodes"][3]["indicesShape"]=Json::array({3});
    reject(bad,"tensor-input","scatter_add does not accept indicesShape");
    bad=request;bad["nodes"][3]["indices"]=1;
    reject(bad,"tensor-input","indices must be a bounded array");
    bad=request;bad["nodes"][3]["indices"]=Json::array();
    bad["nodes"][3]["indices"].get_ref<Json::array_t&>().resize((1u<<20)+1,Json(0));
    reject(bad,"tensor-input","indices must be a bounded array");
    for(const auto& value:{Json(1.5),Json("1"),Json(true),Json((std::numeric_limits<std::uint64_t>::max)())}) {
        bad=request;bad["nodes"][3]["indices"]=Json::array({2,value,2});
        reject(bad,"tensor-input","indices must contain signed 64-bit integers");
    }
    bad=request;bad["nodes"][3]["indices"]=Json::array({2,-1,2});
    reject(bad,"tensor-graph","Graph scatter_add index outside axis extent");
    bad=request;bad["nodes"][3]["indices"]=Json::array({2,3,2});
    reject(bad,"tensor-graph","Graph scatter_add index outside axis extent");
    bad=request;bad["nodes"][3]["axis"]=2;
    reject(bad,"tensor-graph","Graph scatter_add requires a valid explicit axis");
    bad=request;bad["nodes"][3]["indices"]=Json::array({2,0});
    reject(bad,"tensor-graph","Graph scatter_add updates shape differs");
}
