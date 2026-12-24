// SPDX-License-Identifier: Apache-2.0
#include "msvc_incremental.hpp"
#include <algorithm>
#include <stdexcept>

int main() {
    cx::msvc::ActionObservation before;
    before.toolset = "14.40"; before.sdk = "10.0.22621.0"; before.target = "x64";
    before.runtime = "MDd"; before.configuration = "dev";
    before.argv = {"cl.exe", "/std:c++20", "source.cpp"};
    before.environment = {{"INCLUDE", "sdk-one/include"}};
    before.inputs = {{"source.cpp", true, 10, 42}};
    before.outputs = {{"source.obj", true, 20, 43}};
    before.sources = {"source.cpp"};
    auto current = before;
    current.environment["INCLUDE"] = "sdk-two/include";
    const auto decision = cx::msvc::compare(before, current);
    if (!decision.rebuild || std::find(decision.reasons.begin(), decision.reasons.end(), "options_changed") == decision.reasons.end())
        throw std::runtime_error("MSVC environment changes must invalidate the action");
    const auto value = cx::msvc::to_json(current);
    if (value.at("environment").at("INCLUDE") != "sdk-two/include")
        throw std::runtime_error("MSVC action state must retain the effective child environment");
}
