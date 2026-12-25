// SPDX-License-Identifier: Apache-2.0
#include "tensor_graph_command.hpp"
#include <cassert>
using namespace cx;
int main() {
    Options options;
    options.tensor_backend="cpu";
    const auto fixture=[](const Json &input,const Json &unary) {
        return Json{{"nodes",Json::array({input,unary})},{"outputs",Json::array({"y"})}};
    };
    Json input={{"id","x"},{"op","input"},{"value",Json::array({-1,2})}};
    Json unary={{"id","y"},{"op","relu"},{"inputs",Json::array({"x"})}};
    auto check=[&](const Json &doc) {
        const auto report=tensor_graph_request(options,doc);
        assert(report["backend"]=="cpu");
        assert(report["outputs"][0]["shape"]==Json::array({2}));
        assert(report["outputs"][0]["values"]==Json::array({0,2}));
    };
    check(fixture(input,unary));
    auto typed_input=input;typed_input["type"]="input";typed_input.erase("op");
    auto typed_unary=unary;typed_unary["type"]="relu";typed_unary.erase("op");
    check(fixture(typed_input,typed_unary)); // legacy type alias
    auto both_input=input;both_input["type"]="input";
    auto both_unary=unary;both_unary["type"]="relu";
    check(fixture(both_input,both_unary));
    auto reject=[&](const Json &doc,const char *message) {
        bool rejected=false;
        try {(void)tensor_graph_request(options,doc);}
        catch(const internal::Failure &e) {
            assert(e.code=="tensor-input");assert(string(e.what())==message);rejected=true;
        }
        assert(rejected);
    };
    auto wrong=input;wrong["type"]="constant";
    reject(fixture(wrong,unary),"conflicting graph node op and type");
    wrong=unary;wrong["type"]="sigmoid";
    reject(fixture(input,wrong),"conflicting graph node op and type");
    for(const Json &m : {Json(nullptr),Json(false),Json(1),Json::array()}) {
        wrong=unary;wrong["type"]=m;
        reject(fixture(input,wrong),"node type must be a string");
    }
    wrong=typed_unary;wrong["type"]=false;
    reject(fixture(input,wrong),"node type must be a string");
    wrong=typed_unary;wrong["op"]=0;
    reject(fixture(input,wrong),"node op must be a string");
}
