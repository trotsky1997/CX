// SPDX-License-Identifier: Apache-2.0
#include "msvc_pch_configuration.hpp"
#include "msvc_pch.hpp"

#include <cassert>
#include <string>

using namespace cx;
using namespace cx::msvc;

int main() {
    const auto manifest = Json::parse(R"json({
      "target":"app", "architecture":"x64", "header":"pch.hpp",
      "creator":"src/pch.cpp", "outputDirectory":"build/pch",
      "configurations":[
        {"configuration":"Debug", "runtime":"/MDd", "flags":["/EHsc","/Od","/MDd"]},
        {"configuration":"Release", "runtime":"/MD", "flags":["/EHsc","/O2","/MD"]},
        {"configuration":"Debug", "runtime":"/MTd", "flags":["/EHsc","/Od","/MTd"]},
        {"configuration":"Release", "runtime":"/MT", "flags":["/EHsc","/O2","/MT"]}
      ]
    })json");
    const auto sources = Json::parse(R"json([
      {"source":"src/pch.cpp","language":"c++"},
      {"source":"src/main.cpp","language":"c++"},
      {"source":"src/math.ixx","language":"c++","kind":"module-interface"},
      {"source":"include/stdlib.hpp","language":"c++","headerUnit":true},
      {"source":"src/plain.c","language":"c"}
    ])json");
    const Path root = path("workspace");
    std::set<std::string> outputs;
    for (const auto& config : manifest["configurations"]) {
        Json request = manifest;
        request["configuration"] = config["configuration"];
        request["runtime"] = config["runtime"];
        Json units = sources;
        for (auto& unit : units) unit["flags"] = config["flags"];
        const auto plan = plan_pch_configuration(root, request, units);
        assert(plan["ok"] == true && plan["errors"].empty());
        assert(plan["groups"].size() == 1);
        const auto& group = plan["groups"][0];
        const auto output = group["output"].get<std::string>();
        assert(outputs.insert(output).second);
        assert(group["consumers"].size() == 1);
        assert(plan["units"][0]["pch"]["mode"] == "create");
        assert(plan["units"][1]["pch"]["mode"] == "use");
        for (std::size_t i = 2; i < units.size(); ++i) assert(!plan["units"][i].contains("pch"));

        for (std::size_t i = 0; i < 2; ++i) {
            Strings args;
            Json metadata = Json::object(), records = Json::array();
            append_pch_arguments(plan["units"][i], root, args, metadata, records);
            assert(args.size() == 3);
            assert(args[0] == (i == 0 ? "/Ycpch.hpp" : "/Yupch.hpp"));
            assert(args[1].find("/Fp") == 0 && args[2] == "/FIpch.hpp");
            assert(records.size() == 1);
            assert(records[0]["kind"] == (i == 0 ? "output" : "dependency"));
            assert(records[0]["path"] == metadata["pch"]["path"]);
        }
    }

    Json request = manifest;
    request["configuration"] = "Debug";
    request["runtime"] = "/MDd";
    Json units = sources;
    for (auto& unit : units) unit["flags"] = Json::array({"/EHsc", "/Od", "/MDd"});
    units[1]["flags"] = Json::array({"/EHsc", "/Od", "/MTd"});
    auto bad = plan_pch_configuration(root, request, units);
    assert(bad["ok"] == false && bad["groups"].empty());
    assert(bad["units"] == units);
    bool mismatch = false;
    for (const auto& error : bad["errors"]) if (error["code"] == "incompatible_flags") mismatch = true;
    assert(mismatch);

    units[1]["flags"] = Json::array({"/EHsc", "/Od", "/MDd", "/Zs"});
    assert(plan_pch_configuration(root, request, units)["ok"] == false);
    units[1]["flags"] = units[0]["flags"];
    units[0]["kind"] = "header-unit";
    bad = plan_pch_configuration(root, request, units);
    assert(bad["ok"] == false && bad["errors"][0]["code"] == "incompatible_creator");
    units[0].erase("kind");
    units.push_back(units[0]);
    bad = plan_pch_configuration(root, request, units);
    assert(bad["ok"] == false && bad["errors"][0]["code"] == "duplicate_source");
    units.erase(units.end() - 1);
    request["creator"] = "src/missing.cpp";
    bad = plan_pch_configuration(root, request, units);
    assert(bad["ok"] == false && bad["errors"][0]["code"] == "missing_creator");
    return 0;
}
