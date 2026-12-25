// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"

#include <cassert>
#include <string>

using namespace cx::upstream_native;
using cx::Json;
using cx::string;

namespace {

const Json& record_with_id(const CollectionResult& result, const string& id) {
    for (const auto& record : result.records)
        if (record.at("id") == id) return record;
    assert(false);
    return result.records.at(0);
}

bool has_dependency(const Json& package, const string& name, const string& role) {
    for (const auto& dependency : package.at("dependencies"))
        if (dependency.at("name") == name && dependency.at("role") == role) return true;
    return false;
}

void check_record(const Json& record, const string& name, const string& version) {
    assert(record.at("format") == "cx-upstream-record/1");
    const Json& identity = record.at("identity");
    const Json& package = record.at("package");
    assert(identity.at("provider") == "homebrew");
    assert(identity.at("registry") == "homebrew/core");
    assert(identity.at("name") == name);
    assert(identity.at("version") == version);
    assert(package.at("format") == "cx-package/1");
    assert(package.at("name") == name);
    assert(package.at("version") == version);
    assert(package.at("variant") == identity.at("variant"));
    assert(package.at("revision") == identity.at("revision"));
    assert(package.at("dependencies").is_array());
    assert(record.at("observed").at("metadataOnly") == true);
    assert(record.at("observed").at("resolverAuthorized") == false);
}

} // namespace

int main() {
    CollectionInput input;
    input.registry = "homebrew/core";
    input.snapshot = "fixture-current";
    input.documents["formula.json"] = R"([
      {
        "name":"libdemo","full_name":"homebrew/core/libdemo","tap":"homebrew/core",
        "desc":"Demo library","homepage":"https://example.invalid/libdemo","license":"MIT",
        "version":"2.4.1","revision":3,
        "versions":{"stable":"2.4.1","head":"HEAD","bottle":true},
        "aliases":["libdemo@2"],"oldnames":["old-libdemo"],
        "urls":{"stable":{"url":"https://example.invalid/libdemo-2.4.1.tar.gz","tag":null,"revision":null}},
        "dependencies":["zlib"],"build_dependencies":["cmake"],
        "bottle":{"stable":{"rebuild":1,"root_url":"https://example.invalid/bottles",
          "files":{"arm64_sonoma":{"url":"https://example.invalid/libdemo.arm64_sonoma.bottle.tar.gz","sha256":"abc"},
                    "x86_64_linux":{"url":"https://example.invalid/libdemo.x86_64_linux.bottle.tar.gz","sha256":"def"}}}}
      }
    ])";
    input.documents["cask.json"] = R"([{"token":"demo-app","version":"5.0","revision":1,
      "url":"https://example.invalid/demo.dmg","sha256":"1234","auto_updates":true,
      "depends_on":{"macos":">= :ventura"}}])";

    const CollectionResult result = collect_homebrew(input);
    assert(result.records.is_array());
    assert(result.records.size() == 5);
    assert(result.coverage.at("completeForInput") == true);
    assert(result.issues.empty());
    const Json& formula = record_with_id(result, "homebrew/homebrew/core/formula:libdemo#arm64_sonoma");
    check_record(formula, "libdemo", "2.4.1");
    assert(formula.at("identity").at("revision") == 3);
    assert(formula.at("package").at("variant").at("bottleTag") == "arm64_sonoma");
    assert(formula.at("package").at("variant").at("bottleRebuild") == 1);
    assert(has_dependency(formula.at("package"), "zlib", "dependencies"));
    assert(has_dependency(formula.at("package"), "cmake", "build_dependencies"));
    const Json& alias = record_with_id(result, "homebrew/homebrew/core/formula:libdemo#alias:libdemo@2:arm64_sonoma");
    check_record(alias, "libdemo@2", "2.4.1");
    assert(alias.at("package").at("metadata").at("aliasOf") == "libdemo");
    const Json& cask = record_with_id(result, "homebrew/homebrew/core/cask:demo-app");
    check_record(cask, "demo-app", "5.0");
    assert(cask.at("package").at("variant").at("auto_updates") == true);
    assert(cask.at("package").at("dependencies").at(0).at("requirement") == ">= :ventura");

    CollectionInput single;
    single.registry = "homebrew/core";
    single.snapshot = "formula-object";
    single.documents["formula/demo.json"] = R"({"name":"demo","version":"1.0","revision":0,
      "ruby_source_path":"Formula/d/demo.rb","aliases":["demo@1"]})";
    const CollectionResult current = collect_homebrew(single);
    assert(current.records.size() == 2);
    assert(current.issues.empty());
    const Json& demo = record_with_id(current, "homebrew/homebrew/core/formula:demo");
    check_record(demo, "demo", "1.0");
    assert(demo.at("package").at("metadata").at("ruby_source_path") == "Formula/d/demo.rb");

    CollectionInput varied;
    varied.registry = "homebrew/core";
    varied.snapshot = "platform-fixture";
    varied.documents["formula.json"] = R"({
      "name":"tool","version":"2.0","revision":2,"desc":"Shared description",
      "aliases":["tool@2"],"dependencies":["zlib"],"build_dependencies":["cmake"],
      "variations":{
        "arm64_sonoma":{"dependencies":["libfoo"],"revision":4},
        "x86_64_linux":{"build_dependencies":[]},
        "other_platform":{"version":"2.1"},
        "invalid":null
      }
    })";
    varied.documents["cask.json"] = R"({
      "token":"app","version":"5.0","revision":1,"url":"https://example.invalid/base.dmg",
      "auto_updates":false,"depends_on":{"macos":">= :ventura"},
      "variations":{
        "arm64_sonoma":{"url":"https://example.invalid/arm.dmg","auto_updates":true,
          "depends_on":{"macos":">= :sonoma"}},
        "x86_64_linux":{"depends_on":{}},
        "other_platform":{},"invalid":null
      }
    })";
    const CollectionResult expanded = collect_homebrew(varied);
    assert(expanded.issues.empty());
    // Base formula and alias, three variations and their aliases, and four casks.
    assert(expanded.records.size() == 12);
    const Json& base = record_with_id(expanded, "homebrew/homebrew/core/formula:tool");
    check_record(base, "tool", "2.0");
    assert(has_dependency(base.at("package"), "zlib", "dependencies"));
    const Json& arm = record_with_id(expanded, "homebrew/homebrew/core/formula:tool#variation:arm64_sonoma");
    check_record(arm, "tool", "2.0");
    const Json& arm_package = arm.at("package");
    assert(arm_package.at("revision") == 4);
    assert(arm_package.at("variant").at("platform") == "arm64_sonoma");
    assert(arm_package.at("metadata").at("desc") == "Shared description");
    assert(has_dependency(arm_package, "libfoo", "dependencies"));
    assert(!has_dependency(arm_package, "zlib", "dependencies"));
    assert(has_dependency(arm_package, "cmake", "build_dependencies"));
    const Json& linux = record_with_id(expanded, "homebrew/homebrew/core/formula:tool#variation:x86_64_linux");
    check_record(linux, "tool", "2.0");
    assert(has_dependency(linux.at("package"), "zlib", "dependencies"));
    assert(!has_dependency(linux.at("package"), "cmake", "build_dependencies"));
    const Json& other = record_with_id(expanded, "homebrew/homebrew/core/formula:tool#variation:other_platform");
    check_record(other, "tool", "2.1");
    assert(other.at("package").at("revision") == 2);
    const Json& arm_alias = record_with_id(expanded, "homebrew/homebrew/core/formula:tool#alias:tool@2:variation:arm64_sonoma");
    check_record(arm_alias, "tool@2", "2.0");
    assert(arm_alias.at("package").at("metadata").at("aliasOf") == "tool");
    const Json& cask_base = record_with_id(expanded, "homebrew/homebrew/core/cask:app");
    check_record(cask_base, "app", "5.0");
    assert(cask_base.at("package").at("variant").at("auto_updates") == false);
    const Json& cask_arm = record_with_id(expanded, "homebrew/homebrew/core/cask:app#variation:arm64_sonoma");
    check_record(cask_arm, "app", "5.0");
    assert(cask_arm.at("package").at("revision") == 1);
    assert(cask_arm.at("package").at("variant").at("platform") == "arm64_sonoma");
    assert(cask_arm.at("package").at("variant").at("auto_updates") == true);
    assert(cask_arm.at("package").at("variant").at("url") == "https://example.invalid/arm.dmg");
    assert(cask_arm.at("package").at("dependencies").at(0).at("requirement") == ">= :sonoma");
    const Json& cask_linux = record_with_id(expanded, "homebrew/homebrew/core/cask:app#variation:x86_64_linux");
    assert(cask_linux.at("package").at("dependencies").empty());
    const Json& cask_other = record_with_id(expanded, "homebrew/homebrew/core/cask:app#variation:other_platform");
    assert(cask_other.at("package").at("dependencies") == cask_base.at("package").at("dependencies"));
    CollectionInput intent;
    intent.registry = "homebrew/core";
    intent.snapshot = "dependency-intent";
    intent.documents["formula.json"] = R"({
      "name":"intent", "version":"1.0", "aliases":["intent@1"],
      "dependencies":[{"base-lib": {"version": "1.2"}}],
      "uses_from_macos":["base-os"], "uses_from_macos_bounds":[{"since":"ventura"}],
      "variations":{
        "arm64_sonoma":{"dependencies":[{"name":"arm-lib","requirement":{"minimum":"2"}}],
          "uses_from_macos":[{"arm-os":{"version":"new"}}],
          "uses_from_macos_bounds":[{"since":"sonoma"}]},
        "x86_64_linux":{"uses_from_macos":["linux-os"]},
        "inherited":{},
        "clear":{"uses_from_macos":[]}
      }
    })";
    const auto observed = collect_homebrew(intent);
    assert(observed.issues.empty() && observed.records.size() == 10);
    for (const auto& row : observed.records) {
        assert(row["capability"] == "metadata-only");
        assert(row["observed"]["resolverAuthorized"] == false);
        const auto& package = row["package"];
        const auto& deps = package["dependencies"];
        const string platform = package["variant"].value("platform", string{});
        if (platform == "arm64_sonoma") {
            assert(deps.size() == 2);
            assert(deps[0]["name"] == "arm-lib" && deps[0]["requirement"]["minimum"] == "2");
            assert(deps[1]["name"] == "arm-os" && deps[1]["requirement"]["version"] == "new");
            assert(deps[1]["bounds"]["since"] == "sonoma");
        } else {
            assert(deps[0]["name"] == "base-lib" && deps[0]["requirement"]["version"] == "1.2");
            if (platform == "clear") assert(deps.size() == 1);
            else if (platform == "x86_64_linux") {
                assert(deps.size() == 2 && deps[1]["name"] == "linux-os");
                assert(!deps[1].contains("bounds"));
            } else {
                assert(deps.size() == 2 && deps[1]["name"] == "base-os");
                assert(deps[1]["bounds"]["since"] == "ventura");
            }
        }
    }
    return 0;
}
