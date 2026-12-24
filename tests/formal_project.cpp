// SPDX-License-Identifier: Apache-2.0
#include "../src/formal_project.hpp"
#include <filesystem>
#include <stdexcept>

namespace {
using namespace cx;
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
template<class F> void rejects(F action) {
    try { action(); }
    catch (const std::runtime_error&) { return; }
    throw std::runtime_error("expected configuration failure");
}
}
int main() {
    using namespace cx;
    using namespace cx::formal;
    const Path descriptor = std::filesystem::current_path() / "cx-formal.json";
    const string source = R"({"schema":"cx-formal/1","roots":["src"],"modules":{"A":"src/A.lean","A.B":"src/A/B.lean"},"toolchain":{"lean":"bin/lean","lake":"bin/lake"},"theorems":["A.z","A.a"],"axioms":["A.assumption"]})";
    auto project = parse(source, descriptor);
    require(project.modules.at("A.B") == "src/A/B.lean", "module mapping");
    require(project.toolchain.lean == "bin/lean", "explicit tool path");
    require(project.theorems == Strings({"A.a", "A.z"}), "canonical declaration order");
    require(resolve(project, "src/A.lean") == std::filesystem::weakly_canonical(descriptor.parent_path() / "src/A.lean"), "descriptor-relative resolution");
    auto output = canonical(project);
    require(canonical(parse(output, descriptor)) == output, "canonical round trip");
    Json doc = Json::parse(source);
    auto bad = doc;
    bad.erase("schema");
    rejects([&] { parse(bad.dump(), descriptor); });
    bad = doc; bad["schema"] = "cx-formal/2";
    rejects([&] { parse(bad.dump(), descriptor); });
    bad = doc; bad.erase("roots");
    rejects([&] { parse(bad.dump(), descriptor); });
    bad = doc; bad["modules"]["A"] = "../A.lean";
    rejects([&] { parse(bad.dump(), descriptor); });
    bad = doc; bad["modules"]["A"] = "other/A.lean";
    rejects([&] { parse(bad.dump(), descriptor); });
    bad = doc; bad["modules"]["A"] = "src/A/B.lean";
    rejects([&] { parse(bad.dump(), descriptor); });
    bad = doc; bad["toolchain"]["lean"] = "C:/lean.exe";
    rejects([&] { parse(bad.dump(), descriptor); });
    bad = doc; bad["axioms"] = Json::array({"A.a"});
    rejects([&] { parse(bad.dump(), descriptor); });
    bad = doc; bad["theorems"] = Json::array({"A.a", "A.a"});
    rejects([&] { parse(bad.dump(), descriptor); });
    rejects([&] { parse(R"({"schema":"cx-formal/1","schema":"cx-formal/1"})", descriptor); });
    rejects([&] { parse("{", descriptor); });
    rejects([&] { resolve(project, "src/../../outside"); });
    // Use an existing artifact as the destination to exercise overwrite refusal
    // without creating or modifying files in the unit test.
    auto existing = std::filesystem::path(__FILE__).parent_path().parent_path();
    if (std::filesystem::exists(existing / "cx-formal.json") ||
        std::filesystem::exists(existing / "Proofs.lean") ||
        std::filesystem::exists(existing / "lean-toolchain"))
        rejects([&] { initial_files(existing, "leanprover/lean4:v4.19.0"); });
    rejects([&] { initial_files(existing, "bad\nvalue"); });
    return 0;
}
