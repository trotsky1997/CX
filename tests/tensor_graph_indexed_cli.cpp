// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
#include <limits>
using namespace cx;
int main() {
    Options options;
    options.tensor_backend="cpu";
    const auto request=Json::parse(R"({
      "nodes":[{"id":"x","op":"input","value":[[1,2,3,4],[5,6,7,8]]},
               {"id":"s","op":"index_select","axis":1,"indices":[3,1,3],"inputs":["x"]},
               {"id":"g","op":"gather","axis":1,"indicesShape":[2,3],"indices":[3,1,3,0,2,2],"inputs":["x"]},
               {"id":"subset","op":"gather","axis":1,"indicesShape":[1,2],"indices":[2,0],"inputs":["x"]},
               {"id":"empty","op":"index_select","axis":1,"indices":[],"inputs":["x"]},
               {"id":"emptyG","op":"gather","axis":1,"indicesShape":[2,0],"indices":[],"inputs":["x"]},
               {"id":"seed","op":"constant","shape":[2,3],"values":[1,2,3,4,5,6]},
               {"id":"sw","op":"mul","inputs":["s","seed"]},
               {"id":"gw","op":"mul","inputs":["g","seed"]},
               {"id":"sumS","op":"sum","inputs":["sw"]},
               {"id":"sumG","op":"sum","inputs":["gw"]},
               {"id":"loss","op":"add","inputs":["sumS","sumG"]}],
      "outputs":["s","g","subset","empty","emptyG","loss"],"gradients":{"loss":"loss","wrt":["x","x"]}})");
    const auto report=tensor_graph_request(options,request);
    assert(report["format"]=="cx-tensor-result/1" && report["backend"]=="cpu");
    const auto& out=report["outputs"];
    assert(out[0]["shape"]==Json::array({2,3}) && out[0]["values"]==Json::array({4,2,4,8,6,8}));
    assert(out[1]["shape"]==Json::array({2,3}) && out[1]["values"]==Json::array({4,2,4,5,7,7}));
    assert(out[2]["shape"]==Json::array({1,2}) && out[2]["values"]==Json::array({3,1}));
    assert(out[3]["shape"]==Json::array({2,0}) && out[3]["values"]==Json::array());
    assert(out[4]["shape"]==Json::array({2,0}) && out[4]["values"]==Json::array());
    assert(out[5]["shape"]==Json::array() && out[5]["values"]==Json::array({247}));
    const auto& grad=report["gradients"]["values"];
    assert(grad[0]["shape"]==Json::array({2,4}) && grad[0]["values"]==Json::array({0,4,0,8,4,5,11,10}));
    assert(grad[1]==grad[0]);

    auto reject=[&](const Json& req,const char* code,const char* message){
        bool caught=false;
        try {(void)tensor_graph_request(options,req);}
        catch(const internal::Failure& error){assert(error.code==code && string(error.what())==message);caught=true;}
        assert(caught);
    };
    auto bad=request;bad["nodes"][1].erase("axis");
    reject(bad,"tensor-input","index_select and gather require axis and indices");
    bad=request;bad["nodes"][2].erase("indices");
    reject(bad,"tensor-input","index_select and gather require axis and indices");
    bad=request;bad["nodes"][1]["indices"]=1;
    reject(bad,"tensor-input","indices must be a bounded array");
    bad=request;bad["nodes"][1]["indices"]=Json::array();
    bad["nodes"][1]["indices"].get_ref<Json::array_t&>().resize((1u<<20)+1,Json(0));
    reject(bad,"tensor-input","indices must be a bounded array");
    for(const auto& value:{Json(1.5),Json("1"),Json(true),Json((std::numeric_limits<std::uint64_t>::max)())}) {
        bad=request;bad["nodes"][1]["indices"]=Json::array({value});
        reject(bad,"tensor-input","indices must contain signed 64-bit integers");
    }
    bad=request;bad["nodes"][1]["indices"]=Json::array({-1});
    reject(bad,"tensor-graph","Graph index selection outside axis extent");
    bad=request;bad["nodes"][1]["indices"]=Json::array({4});
    reject(bad,"tensor-graph","Graph index selection outside axis extent");
    bad=request;bad["nodes"][1]["axis"]=2;
    reject(bad,"tensor-graph","Graph index selection requires a valid axis");
    bad=request;bad["nodes"][1]["indicesShape"]=Json::array({3});
    reject(bad,"tensor-input","index_select does not accept indicesShape");
    bad=request;bad["nodes"][2].erase("indicesShape");
    reject(bad,"tensor-input","gather requires indicesShape");
    bad=request;bad["nodes"][2]["indicesShape"]=Json::array({6});
    reject(bad,"tensor-graph","Graph gather indices rank differs");
    bad=request;bad["nodes"][2]["indicesShape"]=Json::array({2,2});
    reject(bad,"tensor-graph","Graph gather index count differs from shape");
    bad=request;bad["nodes"][2]["indicesShape"]=Json::array({3,2});
    reject(bad,"tensor-graph","Graph gather extent exceeds input");
    bad=request;bad["nodes"][2]["indices"][0]=-1;
    reject(bad,"tensor-graph","Graph gather index outside axis extent");
}
