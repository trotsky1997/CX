// SPDX-License-Identifier: Apache-2.0
#include "cli_manifest.hpp"

static int check_globals() {
    using namespace cx;
    using namespace cx::cli;

    auto directory = directory_manifest();
    auto manifest_path = manifest_path_manifest();
    auto owned_directory = std::move(directory);
    auto owned_manifest_path = std::move(manifest_path);

    const auto& d = owned_directory;
    if (d.at("name").get_ref<const string&>() != "--directory") return 1;
    if (d.at("names").at(0).get_ref<const string&>() != "-C") return 2;
    if (d.at("names").at(1).get_ref<const string&>() != "--directory") return 3;
    if (d.at("scope").get_ref<const string&>() != "global-prefix") return 4;
    if (d.at("type").get_ref<const string&>() != "PATH") return 5;
    if (d.at("arity").get<int>() != 1) return 6;
    if (d.at("required").get<bool>()) return 7;
    if (d.at("repeated").get<bool>()) return 8;
    if (d.at("positional").get<bool>()) return 9;
    if (d.at("description").get_ref<const string&>() != string(directory_description.data(), directory_description.size())) return 10;

    const auto& m = owned_manifest_path;
    if (m.at("name").get_ref<const string&>() != "--manifest-path") return 11;
    if (m.at("names").at(0).get_ref<const string&>() != "--manifest-path") return 12;
    if (m.at("scope").get_ref<const string&>() != "global-prefix") return 13;
    if (m.at("arity").get<int>() != 1) return 14;
    if (m.at("type").get_ref<const string&>() != "PATH") return 15;
    if (m.at("required").get<bool>()) return 16;
    if (m.at("repeated").get<bool>()) return 17;
    if (m.at("positional").get<bool>()) return 18;
    if (m.at("description").get_ref<const string&>().empty()) return 19;

    const auto& paths = m.at("supportedPaths");
    if (!paths.is_array() || paths.size() != 14) return 20;
    constexpr const char* expected[][2] = {
        {"project", "config"}, {"project", "metadata"}, {"project", "plan"},
        {"build", ""}, {"run", ""}, {"check", ""}, {"test", ""},
        {"lock", ""}, {"sync", ""}, {"add", ""}, {"remove", ""},
        {"pkg", "tree"}, {"update", ""}, {"pkg", "why"}
    };
    for (std::size_t i = 0; i < 14; ++i) {
        const auto& path = paths.at(i);
        const bool pair = expected[i][1][0] != 0;
        if (!path.is_array() || path.size() != (pair ? 2 : 1)) return 21 + static_cast<int>(i);
        if (path.at(0).get_ref<const string&>() != expected[i][0]) return 21 + static_cast<int>(i);
        if (pair && path.at(1).get_ref<const string&>() != expected[i][1]) return 21 + static_cast<int>(i);
    }
    return 0;
}

int main() {
    if (const int error = check_globals()) return 50 + error;
    using namespace cx;
    using namespace cx::cli;
    Catalog catalog("");
    auto* build = catalog.command("build", "Build");
    string mode;
    int jobs = 1;
    bool watch = false;
    auto* field = build->option("--mode", mode)->choices({"a", "b"});
    auto* count = build->option("-j,--jobs", jobs)->between(1, 32)->needs(field);
    build->flag("--watch", watch)->excludes(count);
    catalog.command("info", "Info");
    const auto report = describe_cli_v2(catalog, "test", [](const string&) { return false; });
    const auto& globals = report.at("globalOptions");
    if (globals.at(0).at("name") != "--directory" ||
        globals.at(0).at("names") != Json::array({"-C", "--directory"})) return 1;
    const auto& paths = globals.at(1).at("supportedPaths");
    if (paths.size() != 14 || paths.at(0) != Json::array({"project", "config"}) ||
        paths.at(3) != Json::array({"build"}) || paths.at(13) != Json::array({"pkg", "why"})) return 2;
    const auto& commands = report.at("commands");
    if (commands.size() != 2 || commands.at(1).at("path") != Json::array({"pkg", "info"})) return 3;
    const auto& options = commands.at(0).at("options");
    if (options.at(1).at("validation").at("choices") != Json::array({"a", "b"}) ||
        options.at(2).at("names") != Json::array({"-j", "--jobs"}) ||
        options.at(2).at("requires") != Json::array({"--mode"}) ||
        options.at(3).at("conflicts") != Json::array({"--jobs"})) return 4;
    if (!build->parse({"cx", "build", "--mode=b", "-j4"}) || mode != "b" || jobs != 4 || watch) return 5;
    if (build->parse({"cx", "build", "-h"})) return 6;
    return 42;
}
