// SPDX-License-Identifier: Apache-2.0
#include "../src/native_capnp_workflow.hpp"
#include "../src/native_workflow.hpp"
#include "../src/manifest.hpp"
#include <algorithm>
#include <cassert>
using namespace cx;
namespace {
template<class Work> void rejects(Work work) { bool rejected = false; try { work(); } catch (const internal::Failure&) { rejected = true; } assert(rejected); }
bool contains(const Json& values, const string& value) { return std::find(values.begin(), values.end(), Json(value)) != values.end(); }
}
int main() {
    Temp arena; const auto root = fs::absolute(arena.dir).lexically_normal();
    fs::create_directories(root / "schemas");
    write(root / "common.capnp", "@0xbad0bad0bad0bad2; struct Other {}\n");
    write(root / "schemas/person.capnp", "@0xbad0bad0bad0bad1;\nusing Other = import \"../common.capnp\";\nstruct Person { id @0 :UInt64; name @1 :Text; }\n");
    const Json capnp{{"input", "schemas/person.capnp"}, {"stem", "generated/person"}, {"configuration", "Debug"},
        {"namespace", "example"}, {"module", "example.person"}, {"mode", "bound"}};
    const auto files = builtin_capnp_files(root, capnp);
    assert(files.at("materialized") == false && files.at("files").size() == 2);
    assert(contains(files.at("inputs"), "schemas/person.capnp") && contains(files.at("inputs"), "common.capnp"));
    assert(files.at("files").at("Debug/generated/person.hpp").at("source").get<string>().find("struct Person") != string::npos);
    const Json specification{{"actions", Json::array({{{"id", "schema"}, {"builtin", "capnp"}, {"capnp", capnp},
        {"outputs", Json::array({"Debug/generated/person.hpp", "Debug/generated/person.cppm"})}}})}};
    const auto plan = generator_plan(root, specification);
    assert(plan.at("actions")[0].at("builtin") == "capnp");
    assert(plan.at("actions")[0].at("program") == "cx:builtin-capnp");
    assert(plan.at("actions")[0].at("arguments").empty() && plan.at("actions")[0].at("inputs").size() == 2);
    assert(!fs::exists(root / "Debug"));
    Options blocked;
    rejects([&] { run_generators(root, plan, blocked); });
    assert(!fs::exists(root / "Debug"));
    Options permitted; permitted.allow_tools = true;
    const auto executed = run_generators(root, plan, permitted);
    assert(executed.at("ok") == true && executed.at("results")[0].at("generation").at("materialized") == true);
    assert(read(root / "Debug/generated/person.hpp").find("struct Person") != string::npos);
    assert(read(root / "Debug/generated/person.cppm").find("export module example.person;") != string::npos);
    auto undeclared = specification; undeclared["actions"][0]["outputs"] = Json::array({"wrong.hpp"});
    rejects([&] { generator_plan(root, undeclared); });
    auto external = specification; external["actions"][0]["program"] = "external-tool";
    rejects([&] { generator_plan(root, external); });
    auto escaping = capnp; escaping["input"] = "../outside.capnp";
    rejects([&] { builtin_capnp_files(root, escaping); });
    write(root / "new.capnp", "@0xbad0bad0bad0bad3; struct New {}\n");
    write(root / "schemas/person.capnp", "@0xbad0bad0bad0bad1;\nusing New = import \"../new.capnp\";\nstruct Person { id @0 :UInt64; }\n");
    const auto stale = run_generators(root, plan, permitted);
    assert(stale.at("ok") == false && stale.at("results")[0].at("status") != 0);

    const string toml = R"([package]
name = "schema-example"
version = "1"
cpp = 23
[native]
sources = ["main.cpp"]
[[native.generators.actions]]
id = "schema"
builtin = "capnp"
outputs = ["Debug/generated/person.hpp", "Debug/generated/person.cppm"]
[native.generators.actions.capnp]
input = "schemas/person.capnp"
stem = "generated/person"
configuration = "Debug"
namespace = "example"
module = "example.person"
mode = "bound"
)";
    write(root / "cx.toml", toml);
    const auto normalized = check_manifest(parse_toml(toml, u8(root / "cx.toml")), root / "cx.toml", false);
    assert(normalized.at("native").at("generators").at("actions")[0].at("builtin") == "capnp");
}
