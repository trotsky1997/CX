// SPDX-License-Identifier: Apache-2.0
#include "../src/msvc_pch.hpp"

#include <cassert>
#include <stdexcept>

using namespace cx;

namespace {
void rejects(const Json& unit, const Path& dir) {
    Strings args;
    Json metadata = Json::object(), outputs = Json::array();
    bool threw = false;
    try { msvc::append_pch_arguments(unit, dir, args, metadata, outputs); }
    catch (const std::invalid_argument&) { threw = true; }
    assert(threw);
}
}

int main() {
    const Path dir("build");
    {
        Json unit = {{"language", "c++"}, {"pch", {{"mode", "create"},
            {"header", "pch.hpp"}, {"output", "cache/app.pch"}, {"forceInclude", true}}}};
        Strings args;
        Json metadata = Json::object(), outputs = Json::array();
        msvc::append_pch_arguments(unit, dir, args, metadata, outputs);
        assert(args.size() == 3);
        assert(args[0] == "/Ycpch.hpp");
        assert(args[1].find("/Fp") == 0 && args[1].find("app.pch") != std::string::npos);
        assert(args[2] == "/FIpch.hpp");
        assert(metadata["pch"]["mode"] == "create");
        assert(outputs.size() == 1 && outputs[0]["kind"] == "output");
    }
    {
        Json unit = {{"language", "c++"}, {"pch", {{"mode", "use"},
            {"header", "pch.hpp"}, {"output", "cache/app.pch"}}}};
        Strings args;
        Json metadata = Json::object(), outputs = Json::array();
        msvc::append_pch_arguments(unit, dir, args, metadata, outputs);
        assert(args.size() == 2 && args[0] == "/Yupch.hpp");
        assert(outputs.size() == 1 && outputs[0]["kind"] == "dependency");
    }
    rejects(Json{{"language", "c++"}, {"pch", {{"mode", "read"}, {"header", "x.hpp"}, {"output", "x.pch"}}}}, dir);
    rejects(Json{{"language", "c++"}, {"syntaxOnly", true}, {"pch", {{"mode", "use"}, {"header", "x.hpp"}, {"output", "x.pch"}}}}, dir);
    rejects(Json{{"language", "c"}, {"pch", {{"mode", "use"}, {"header", "x.hpp"}, {"output", "x.pch"}}}}, dir);
    rejects(Json{{"language", "c++"}, {"module", true}, {"pch", {{"mode", "use"}, {"header", "x.hpp"}, {"output", "x.pch"}}}}, dir);
    rejects(Json{{"language", "c++"}, {"pch", {{"mode", "create"}, {"header", "x.hpp"}}}}, dir);
}
