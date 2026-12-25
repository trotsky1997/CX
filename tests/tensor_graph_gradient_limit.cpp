// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
using namespace cx;
int main() {
    Options options;
    options.tensor_backend="cpu";
    const auto normal=Json::parse(R"({
      "nodes":[
        {"id":"x","op":"input","value":[1,2]},
        {"id":"other","op":"input","value":[3,4]},
        {"id":"square","op":"mul","inputs":["x","x"]},
        {"id":"loss","op":"sum","inputs":["square"]}],
      "outputs":["loss"],"gradients":{"loss":"loss","wrt":["x","other","x"]}})");
    const auto actual=tensor_graph_request(options,normal);
    assert(actual["outputs"][0]["values"]==Json::array({5}));
    const auto& gradients=actual["gradients"]["values"];
    assert(gradients.size()==3);
    assert(gradients[0]["shape"]==Json::array({2}));
    assert(gradients[0]["values"]==Json::array({2,4}));
    assert(gradients[1]["values"]==Json::array({0,0}));
    assert(gradients[2]==gradients[0]);

    // A disconnected gradient target would still require its declared
    // shape. Only small vectors are loaded; the large gradient is not made.
    const auto large=Json{{"nodes",Json::array({
        Json{{"id","a"},{"op","input"},{"shape",Json::array({16384,1})},{"values",std::vector<int>(16384,1)}},
        Json{{"id","b"},{"op","constant"},{"shape",Json::array({1,16384})},{"values",std::vector<int>(16384,1)}},
        Json{{"id","big"},{"op","matmul"},{"inputs",Json::array({"a","b"})}},
        Json{{"id","loss"},{"op","constant"},{"value",7}}})},
        {"outputs",Json::array({"loss"})},
        {"gradients",{{"loss","loss"},{"wrt",Json::array({"a"})}}}};
    auto reject=[&](const Json& doc,const char *message) {
        bool rejected=false;
        try {(void)tensor_graph_request(options,doc);}
        catch(const internal::Failure &e) {
            assert(e.code=="tensor-graph");assert(string(e.what())==message);rejected=true;
        }
        assert(rejected);
    };
    // With only small wrt, the large unrelated branch stays uncomputed.
    const auto small=tensor_graph_request(options,large);
    assert(small["gradients"]["values"][0]["shape"]==Json::array({16384,1}));
    assert(small["gradients"]["values"][0]["values"]==std::vector<int>(16384,0));
    auto excessive=large;excessive["gradients"]["wrt"]=Json::array({"a","big"});
    reject(excessive,"output exceeds element limit");
    excessive["gradients"]["loss"]="a";
    reject(excessive,"Loss must be a scalar f32 node");
}
