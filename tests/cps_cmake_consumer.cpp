// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_cmake_consumer.hpp"

#include <cassert>
#include <string>

namespace {
using namespace cx::cps;

void absolute_consumer() {
    Usage use;
    use.includes = {"/opt/SDK With Spaces/include"};
    use.definitions = {"PRODUCT_NAME=\"Example SDK\"", "VALUE=42"};
    use.compile_flags = {"-Wall", "-fvisibility=hidden"};
    use.compile_features = {"cxx_std_20", "c_std_11"};
    use.link_libraries = {"/opt/SDK With Spaces/lib/libexample.a", "m"};
    use.link_flags = {"-pthread"};
    auto result = cmake_consumer(use, {"Example::Core"});
    assert(result);
    const auto& text = *result;
    assert(text.find("add_library([[Example::Core]] INTERFACE IMPORTED GLOBAL)") != std::string::npos);
    assert(text.find("[[/opt/SDK With Spaces/include]]") != std::string::npos);
    assert(text.find("[[PRODUCT_NAME=\"Example SDK\"]]") != std::string::npos);
    assert(text.find("INTERFACE_COMPILE_OPTIONS [[-Wall]]") != std::string::npos);
    assert(text.find("INTERFACE_COMPILE_FEATURES [[cxx_std_20]]") != std::string::npos);
    assert(text.find("INTERFACE_LINK_LIBRARIES [[/opt/SDK With Spaces/lib/libexample.a]]") != std::string::npos);
    assert(text.find("INTERFACE_LINK_LIBRARIES [[m]]") != std::string::npos);
    assert(text.find("INTERFACE_LINK_OPTIONS [[-pthread]]") != std::string::npos);
}

void relocated_consumer() {
    Usage use;
    use.includes = {"C:\\SDK Root\\include"};
    use.link_libraries = {"C:/SDK Root/lib/example.lib", "C:/Other/lib/other.lib"};
    auto result = cmake_consumer(use, {"Example::Core", "C:/SDK Root", "../../.."});
    assert(result);
    assert(result->find("${CMAKE_CURRENT_LIST_DIR}/../../..") != std::string::npos);
    assert(result->find("\"${_cx_cps_prefix}/include\"") != std::string::npos);
    assert(result->find("\"${_cx_cps_prefix}/lib/example.lib\"") != std::string::npos);
    assert(result->find("[[C:/Other/lib/other.lib]]") != std::string::npos);
}

void literals_and_rejections() {
    Usage use;
    use.definitions = {"MESSAGE=[a]", "TEXT=\"two words\""};
    auto result = cmake_consumer(use, {"Example"});
    assert(result);
    assert(result->find("[=[MESSAGE=[a]]=]") != std::string::npos);

    use.definitions = {"A=1;B=2"};
    auto rejected = cmake_consumer(use, {"Example"});
    assert(!rejected && rejected.error().code == "cmake-definition");
    use.definitions = {"A=$<CONFIG>"};
    rejected = cmake_consumer(use, {"Example"});
    assert(!rejected && rejected.error().code == "cmake-definition");
    use = {};
    use.module_metadata = {"module.ifc"};
    rejected = cmake_consumer(use, {"Example"});
    assert(!rejected && rejected.error().code == "cmake-module-metadata");
    use = {};
    use.tools = {"/opt/bin/generator"};
    rejected = cmake_consumer(use, {"Example"});
    assert(!rejected && rejected.error().code == "cmake-tools");
    use = {};
    use.compile_features = {"unknown_feature"};
    rejected = cmake_consumer(use, {"Example"});
    assert(!rejected && rejected.error().code == "cmake-compile-feature");
    use = {};
    rejected = cmake_consumer(use, {"Example)\nmessage(FATAL_ERROR injected)"});
    assert(!rejected && rejected.error().code == "cmake-target");
    use.includes = {"relative/include"};
    rejected = cmake_consumer(use, {"Example"});
    assert(!rejected && rejected.error().code == "cmake-include");
}
}

int main() {
    absolute_consumer();
    relocated_consumer();
    literals_and_rejections();
}
