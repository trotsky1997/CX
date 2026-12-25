// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cx/tensor/ggml_graph_bridge.hpp>
#include <cassert>
using namespace cx;
int main() {
    Options options;
    options.tensor_backend="cpu";
    const auto small=Json::parse(R"({
      "nodes":[{"id":"x","op":"input","value":[2,3]},
               {"id":"loss","op":"sum","inputs":["x"]}],
      "outputs":["x","loss","x"],
      "gradients":{"loss":"loss","wrt":["x","x"]}})");
    const auto ok=tensor_graph_request(options,small);
    assert(ok["outputs"][0]["values"]==Json::array({2,3}));
    assert(ok["outputs"][1]["values"]==Json::array({5}));
    assert(ok["outputs"][2]==ok["outputs"][0]);
    assert(ok["gradients"]["values"][0]["values"]==Json::array({1,1}));
    assert(ok["gradients"]["values"][0]==ok["gradients"]["values"][1]);

    const Json fixture={{"nodes",Json::array({
        Json{{"id","a"},{"op","input"},{"shape",Json::array({1024,1})},{"values",std::vector<int>(1024,1)}},
        Json{{"id","b"},{"op","constant"},{"shape",Json::array({1,1024})},{"values",std::vector<int>(1024,1)}},
        Json{{"id","matrix"},{"op","matmul"},{"inputs",Json::array({"a","b"})}},
        Json{{"id","loss"},{"op","constant"},{"value",7}}})},
        {"outputs",Json::array({"matrix","matrix","matrix","matrix","matrix"})}};
    auto rejects=[&](const Json& doc) {
        bool rejected=false;
        try {(void)tensor_graph_request(options,doc);}
        catch(const internal::Failure &e) {
            assert(e.code=="tensor-graph");
            assert(string(e.what())=="graph output budget exceeded");
            rejected=true;
        }
        assert(rejected);
    };
    // Every individual matrix is within the 1-Mi-value output cap.
    // Aggregate repeated outputs exceed 4 Mi values before evaluation.
    rejects(fixture);
    // The exact aggregate boundary must pass cardinality preflight.
    // A disabled strict provider then refuses without materializing
    // four million values solely for this boundary check.
    if (!cx::tensor::ggml_graph_bridge_available()) {
        auto exact=fixture;
        exact["outputs"]=Json::array({"matrix","matrix","matrix","matrix"});
        auto strict=options;strict.tensor_backend="ggml";
        bool provider_refused=false;
        try {(void)tensor_graph_request(strict,exact);}
        catch(const internal::Failure &e) {
            assert(e.code=="tensor-graph");
            assert(string(e.what())=="ggml backend support is not enabled");
            provider_refused=true;
        }
        assert(provider_refused);
    }
    auto combined=fixture;
    combined["outputs"]=Json::array({"matrix","matrix","matrix","matrix"});
    combined["gradients"]={{"loss","loss"},{"wrt",Json::array({"matrix"})}};
    rejects(combined);
    auto gradients=fixture;
    gradients["outputs"]=Json::array({"loss"});
    gradients["gradients"]={{"loss","loss"},{"wrt",Json::array({"matrix","matrix","matrix","matrix"})}};
    rejects(gradients);
}
