// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_bcr_module_deps.hpp"

#include <cassert>

using namespace cx::upstream_native;

int main() {
    {
        const string text =
            "# bazel_dep(name = 'ignored')\n"
            "module(name = 'example')\n"
            "bazel_dep(\n"
            "    name = 'rules_cc',\n"
            "    version = \"0.1.0\",\n"
            "    repo_name = 'cc',\n"
            "    dev_dependency = True, # comment\n"
            ")\n"
            "bazel_dep(name = 'platforms')\n";
        const auto result = parse_bcr_module_deps(text, "modules/example/MODULE.bazel");
        assert(result.issues.empty());
        assert(result.dependencies.size() == 2);
        const Json& first = result.dependencies.at(0);
        assert(first.at("name") == "rules_cc");
        assert(first.at("requirement") == "0.1.0");
        assert(first.at("role") == "build");
        assert(first.at("repo_name") == "cc");
        assert(first.at("dev_dependency") == true);
        assert(first.at("source").at("line") == 3);
        assert(first.at("source").at("column") == 1);
        assert(first.at("source").at("offset") == text.find("bazel_dep(\n"));
        assert(first.at("source").at("path") == "modules/example/MODULE.bazel");
        const Json& second = result.dependencies.at(1);
        assert(second.at("name") == "platforms");
        assert(second.at("requirement") == "");
        assert(second.at("repo_name").is_null());
        assert(second.at("dev_dependency") == false);
    }
    {
        const string text =
            "bazel_dep(version = '1.0', name = 'a', repo_name = None)\n"
            "bazel_dep(name = 'b#c', version = '1)2')\n"
            "bazel_dep(name = 'escaped\\\'name', version = 'x\\\\y')\n";
        const auto result = parse_bcr_module_deps(text, "MODULE.bazel");
        assert(result.issues.empty());
        assert(result.dependencies.size() == 3);
        assert(result.dependencies.at(0).at("repo_name").is_null());
        assert(result.dependencies.at(1).at("name") == "b#c");
        assert(result.dependencies.at(1).at("requirement") == "1)2");
        assert(result.dependencies.at(2).at("name") == "escaped'name");
        assert(result.dependencies.at(2).at("requirement") == "x\\y");
    }
    {
        const string text =
            "description = \"bazel_dep(name = 'fake')\"\n"
            "doc = '''\n"
            "bazel_dep(name = 'fake')\n"
            "'''\n"
            "bazel_dep(name = computed, version = '1')\n"
            "bazel_dep(name = 'a', version = '1' + suffix)\n"
            "bazel_dep(name = 'b', dev_dependency = flag)\n"
            "bazel_dep(**kwargs)\n"
            "bazel_dep(name = 'c', unknown = True)\n"
            "bazel_dep(name = 'd', name = 'e')\n"
            "if enabled:\n"
            "    bazel_dep(name = 'conditional')\n"
            "x = bazel_dep(name = 'expression')\n"
            "bazel_dep(name = 'inline'); other()\n"
            "bazel_dep(name = 'valid')\n";
        const auto result = parse_bcr_module_deps(text, "MODULE.bazel");
        assert(result.dependencies.size() == 1);
        assert(result.dependencies.at(0).at("name") == "valid");
        assert(result.issues.size() == 9);
        assert(result.issues.at(0).at("code") == "unsupported_arguments");
        assert(result.issues.at(0).at("source").at("line") == 5);
        assert(result.issues.at(6).at("code") == "dynamic_context");
        assert(result.issues.at(6).at("source").at("column") == 5);
    }
    {
        const auto result = parse_bcr_module_deps(
            "bazel_dep(name = 'broken'\n", "MODULE.bazel");
        assert(result.dependencies.empty());
        assert(result.issues.size() == 1);
        assert(result.issues.at(0).at("code") == "invalid_call");
    }
    {
        const auto result = parse_bcr_module_deps(
            "bazel_dep(name = 'a', version = get_version())\n"
            "bazel_dep(name = 'b', dev_dependency = False,)\n", "MODULE.bazel");
        assert(result.issues.size() == 1);
        assert(result.dependencies.size() == 1);
        assert(result.dependencies.at(0).at("name") == "b");
    }
    return 0;
}
