// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_workspace_export.hpp"
#include "../src/cps_install_delivery.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
using namespace cx;
using namespace cx::cps;

void require(bool condition, const string& message) {
    if (!condition) throw std::runtime_error(message);
}

template<class T>
T take(Result<T> result) {
    if (!result) throw std::runtime_error(result.error().message);
    return std::move(*result);
}

const char* profile_name() {
#if defined(_WIN32) && defined(__GNUC__) && defined(__x86_64__)
    return "workspace-windows-x64-gnu.json";
#elif defined(__linux__) && defined(__x86_64__)
    return "workspace-linux-x64.json";
#else
    throw std::runtime_error("This example requires Windows x64 GNU or Linux x64");
#endif
}

Json read_json(const Path& file) {
    std::ifstream input(file);
    require(bool(input), "Cannot open " + u8(file));
    return Json::parse(input);
}
}

int main(int argc, char** argv) {
    using namespace cx;
    using namespace cx::cps;
    try {
        require(argc>=5, "Usage: driver workspace-root core-archive logging-archive install-prefix [--regex archive] [--model archive] [--tensor archive] [--tensor-model archive] [--gpui archive] [--test archive] [--async archive] [--app archive] [--ipc archive] [--net archive] [--http archive] [--api archive] [--logging-async archive] [--analyzer archive] [--http-tls-server archive] [--api-tls-server archive] [--api-worker-control archive] [--replace]");
        bool replace=false;
        const std::map<string,string> optional_packages{
            {"--regex","cx-regex"},{"--model","cx-model"},{"--tensor","cx-tensor"},
            {"--tensor-model","cx-tensor-model"},{"--gpui","cx-gpui"},
            {"--test","cx-test"},{"--async","cx-async"},{"--app","cx-app"},
            {"--ipc","cx-ipc"},{"--net","cx-net"},{"--http","cx-http"},{"--api","cx-api"},{"--logging-async","cx-logging-async"},{"--analyzer","cx-analyzer"},
            {"--http-tls-server","cx-http-tls-server"},{"--api-tls-server","cx-api-tls-server"},
            {"--api-worker-control","cx-api-worker-control"}};
        std::map<string,Path> optional_archives;
        for(int index=5;index<argc;++index) {
            const string arg=argv[index];
            if(arg=="--replace"&&!replace) {replace=true;continue;}
            const auto found=optional_packages.find(arg);
            if(found==optional_packages.end()||index+1>=argc||optional_archives.contains(found->second))
                throw std::invalid_argument("Unexpected installer argument: "+arg);
            auto archive=fs::absolute(path(argv[++index])).lexically_normal();
            require(fs::is_regular_file(archive)&&fs::file_size(archive)>0,"Missing "+found->second+" archive");
            optional_archives.emplace(found->second,std::move(archive));
        }
        const auto root = fs::absolute(path(argv[1])).lexically_normal();
        const auto core = fs::absolute(path(argv[2])).lexically_normal();
        const auto logging = fs::absolute(path(argv[3])).lexically_normal();
        const auto prefix = fs::absolute(path(argv[4])).lexically_normal();
        require(*argv[1] && *argv[2] && *argv[3] && *argv[4], "All paths must be explicit");
        require(fs::is_regular_file(core) && fs::file_size(core) > 0, "Missing Core archive");
        require(fs::is_regular_file(logging) && fs::file_size(logging) > 0, "Missing Logging archive");
        require(!fs::equivalent(core, logging), "Two distinct archives are required");

        auto mapping = read_json(root / "examples/cps-self-use" / profile_name());
        Strings names{"cx-core", "cx-logging"};
        std::map<string, Path> archives{{names[0], core}, {names[1], logging}};
        Strings requested{"cx-logging:cx-logging"};
        for(const auto& [name,archive]:optional_archives) {
            names.push_back(name); archives.emplace(name,archive);
            requested.push_back(name+":"+name);
        }
        Json selected = Json::object();
        for (const auto& name : names) {
            auto package = mapping.at("packages").at(name);
            auto debug = package.at("configurations").at("Debug");
            package["configurations"] = {{"Debug", debug}};
            selected[name] = std::move(package);
        }
        mapping["packages"] = std::move(selected);
        mapping["configuration"] = "Debug";
        auto& layouts = mapping["nativeLayout"]["packages"];
        Json focused = Json::array();
        Json artifacts = Json::array();
        for (const auto& name : names) {
            bool found = false;
            for (const auto& original : layouts) {
                if (original.at("package") != name) continue;
                require(!found, "Duplicate native layout: " + name);
                found = true;
                auto layout = original;
                const auto destination = mapping.at("packages").at(name)
                    .at("configurations").at("Debug").at("installedPath");
                layout["configurations"] = Json::array({
                    {{"sourceConfiguration", "dev"}, {"configuration", "Debug"},
                     {"artifacts", Json::array({{{"node", name}, {"destination", destination}}})}}
                });
                artifacts.push_back({{"node", name}, {"component", name}, {"package", name},
                    {"version", layout.at("version")}, {"kind", "static"},
                    {"configuration", "dev"}, {"path", u8(archives.at(name))},
                    {"role", "target"}, {"target", layout.at("target")}, {"linkStatus", "linked"},
                    {"sourceKind","workspace"},{"workspaceMember",name},{"targetTriple",
#if defined(_WIN32)
                        "x86_64-w64-mingw32"
#else
                        "x86_64-linux-gnu"
#endif
                    }});
                focused.push_back(std::move(layout));
            }
            require(found, "Missing native layout: " + name);
        }
        mapping["nativeLayout"]["packages"] = std::move(focused);
        // The caller supplies completed archives. This observation records their
        // declared identity for a portable focused compilation, without a build report.
        const Json report{{"format", "cx-build-artifacts/1"}, {"status", "produced"},
                          {"ok", true}, {"artifacts", artifacts}};
        const auto workspace = take(export_workspace_installation(root, mapping));
        const auto observed = take(observe_workspace_installation(workspace, mapping, report, prefix));
        const auto inputs = take(native_package_layout_input(observed.at("nativeLayout"), prefix, root));
        const auto exports = export_native_package_layouts(inputs, report);
        const auto delivery = take(install_native_package_layouts(exports,replace));
        require(delivery.at("ok") == true, "Installation failed");
        require(delivery.at("manifests").size() == names.size(), "Unexpected installation manifest count");

        std::vector<Package> packages;
        Json descriptors = Json::array();
        for (const auto& name : names) {
            const auto descriptor = prefix / "lib" / "cps" / name / (name + ".cps");
            packages.push_back(take(load_package(descriptor)));
            descriptors.push_back(u8(descriptor));
        }
        ResolveOptions options;
        options.preferences = {"Debug"};
        options.target = mapping.at("platform");
        const auto resolved = take(resolve(packages, requested, options));
        const auto& usage = resolved.usage;
        const auto core_library=u8(prefix/"lib/Debug/libcx-core.a");
        const auto logging_library=u8(prefix/"lib/Debug/libcx-logging.a");
        Strings expected_libraries{core_library,logging_library};
        for(const auto& [name,_]:optional_archives) {
            const auto destination=mapping.at("packages").at(name).at("configurations").at("Debug").at("installedPath").get<string>();
            expected_libraries.push_back(u8(prefix/path(destination)));
        }
        for(const auto& library:expected_libraries) {
            require(std::find(usage.link_libraries.begin(),usage.link_libraries.end(),library)!=usage.link_libraries.end(),
                    "Resolved component did not provide " + library);
        }
        require(!usage.includes.empty(),"Resolved components provide no include directory");
        Json output{{"configuration","Debug"},{"observation","portable-focused-compilation"},
                    {"prefix",u8(prefix)},{"descriptors",descriptors},{"includeDirectories",usage.includes},
                    {"libraries",usage.link_libraries},{"definitions",usage.definitions},
                    {"compileFlags",usage.compile_flags},{"linkFlags",usage.link_flags},
                    {"components",resolved.selected}};
        std::cout << output.dump() << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
