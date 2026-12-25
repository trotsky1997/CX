// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
#include <cmath>
using namespace cx;
int main() {
    Options options;
    options.tensor_backend="cpu";
    const auto unary=Json::parse(R"({
      "nodes":[{"id":"x","op":"input","value":[1,4]},
               {"id":"neg","op":"neg","inputs":["x"]},
               {"id":"sqrt","op":"sqrt","inputs":["x"]},
               {"id":"log","op":"log","inputs":["x"]},
               {"id":"exp","op":"exp","inputs":["neg"]}],
      "outputs":["neg","sqrt","log","exp"]})");
    const auto u=tensor_graph_request(options,unary);
    assert(u["backend"]=="cpu");
    const auto& out=u["outputs"];
    assert(out[0]["values"]==Json::array({-1,-4}));
    assert(out[1]["values"]==Json::array({1,2}));
    assert(out[2]["values"][0]==0);
    assert(std::abs(out[2]["values"][1].get<double>()-std::log(4.0))<1e-6);
    assert(std::abs(out[3]["values"][0].get<double>()-std::exp(-1.0))<1e-6);
    assert(std::abs(out[3]["values"][1].get<double>()-std::exp(-4.0))<1e-6);
    for(const auto& item:out) assert(item["shape"]==Json::array({2}));
    const auto extrema=Json::parse(R"({
      "nodes":[{"id":"a","op":"input","value":[[1,5],[3,2]]},
               {"id":"b","op":"constant","value":[2,4]},
               {"id":"max","op":"maximum","inputs":["a","b"]},
               {"id":"min","op":"minimum","inputs":["a","b"]},
               {"id":"maxcol","op":"reduce_max","axis":0,"keepDims":true,"inputs":["a"]},
               {"id":"minrow","op":"reduce_min","axis":1,"keepDims":true,"inputs":["a"]},
               {"id":"allmax","op":"reduce_max","inputs":["a"]},
               {"id":"allmin","op":"reduce_min","axis":null,"inputs":["a"]}],
      "outputs":["max","min","maxcol","minrow","allmax","allmin"],
      "gradients":{"loss":"allmax","wrt":["a"]}})");
    const auto e=tensor_graph_request(options,extrema);
    const auto& values=e["outputs"];
    assert(values[0]["shape"]==Json::array({2,2}) && values[0]["values"]==Json::array({2,5,3,4}));
    assert(values[1]["shape"]==Json::array({2,2}) && values[1]["values"]==Json::array({1,4,2,2}));
    assert(values[2]["shape"]==Json::array({1,2}) && values[2]["values"]==Json::array({3,5}));
    assert(values[3]["shape"]==Json::array({2,1}) && values[3]["values"]==Json::array({1,2}));
    assert(values[4]["shape"]==Json::array() && values[4]["values"]==Json::array({5}));
    assert(values[5]["shape"]==Json::array() && values[5]["values"]==Json::array({1}));
    assert(e["gradients"]["values"][0]["values"]==Json::array({0,1,0,0}));
    auto rejects=[&](const Json &doc,const char *code,const char *message) {
        bool rejected=false;
        try {(void)tensor_graph_request(options,doc);}
        catch(const internal::Failure &err) {
            assert(err.code==code);assert(string(err.what())==message);rejected=true;
        }
        assert(rejected);
    };
    auto bad=extrema;bad["nodes"][2]["inputs"]=Json::array({"a"});
    rejects(bad,"tensor-input","incorrect graph operation input count");
    bad=unary;bad["nodes"][1]["inputs"]=Json::array({"x","x"});
    rejects(bad,"tensor-input","incorrect graph operation input count");
    bad=extrema;bad["nodes"][4]["axis"]=2;
    rejects(bad,"tensor-graph","Graph reduction axis is outside the rank");
    bad=extrema;bad["nodes"][5]["keepDims"]="true";
    rejects(bad,"tensor-input","keepDims must be a boolean");
}
