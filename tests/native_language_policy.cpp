// SPDX-License-Identifier: Apache-2.0
#include "../src/native_language_policy.hpp"
#include <cassert>
int main() {
    using namespace cx;
    Json library = {{"cpp",29}, {"exports",{"cx.test"}}, {"consumer-cpp",{23,26,29}},
                    {"native",{{"kind","static"},{"modules",true},
                               {"moduleInterfaces",{{"src/test.cppm","PUBLIC"}}}}}};
    assert(native_public_module_library(library));
    assert(native_consumer_modes(library));
    assert(library.at("cpp") == 29);
    auto bad = library;
    bad["consumer-cpp"] = {23,23,29};
    assert(!native_consumer_modes(bad));
    bad = library;
    bad["consumer-cpp"] = {23,26};
    assert(!native_consumer_modes(bad));
    bad = library;
    bad["native"]["moduleInterfaces"]["src/test.cppm"] = "PRIVATE";
    assert(!native_public_module_library(bad));
    assert(!native_consumer_modes(bad));
    bad = library;
    bad["native"].erase("moduleInterfaces");
    assert(!native_public_module_library(bad));
    assert(!native_consumer_modes(bad));
    bad["native"]["moduleInterfaces"] = Json::array({"PUBLIC"});
    assert(!native_public_module_library(bad));
    bad = library;
    bad["native"]["moduleInterfaces"]["before.cppm"] = "PRIVATE";
    assert(native_public_module_library(bad));
    bad = library;
    bad["native"]["kind"] = "app";
    assert(!native_public_module_library(bad));
    bad = library;
    bad["native"]["modules"] = false;
    assert(!native_public_module_library(bad));
    bad = library;
    bad.erase("exports");
    assert(!native_consumer_modes(bad));
    Json effective={{"reflection",true},{"contracts",true},{"annotations",false},
                    {"proposals",{"P2996R13","P3097R3"}}};
    Json omitted=Json::object();
    assert(native_graph_requirements(omitted,effective));
    assert(omitted==effective);
    Json conflict={{"reflection",false}};
    assert(!native_graph_requirements(conflict,effective));
    Json subset={{"reflection",true},{"proposals",{"P2996R13"}}};
    assert(native_graph_requirements(subset,effective) && subset==effective);
    Json unknown={{"proposals",{"P0000R0"}}};
    assert(!native_graph_requirements(unknown,effective));
}
