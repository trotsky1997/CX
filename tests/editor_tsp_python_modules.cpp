// SPDX-License-Identifier: Apache-2.0
#include "editor_advanced_test.hpp"
#include <chrono>
#include <fstream>
using namespace cx;
using namespace cx::editor;
using namespace cx::editor::test;
namespace {
struct Files {
    Path root = fs::temp_directory_path() / path("cx_python_modules_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Files() { fs::create_directories(root); }
    ~Files() { std::error_code error; fs::remove_all(root, error); }
    Path write(const char* name, const char* text = "raise RuntimeError('module lookup must not execute Python')\n") {
        const auto file = root / path(name); fs::create_directories(file.parent_path()); std::ofstream(file, std::ios::binary) << text; return file;
    }
};
Json import_query(const Session& session, const string& uri, Json parts, int dots = 0) {
    return {{"sourceUri", uri}, {"snapshot", session.snapshot}, {"moduleDescriptor", {{"nameParts", std::move(parts)}, {"leadingDots", dots}}}};
}
}
int main() { return run([] {
    Files files;
    const auto source = files.write("src/pkg/main.py");
    files.write("src/pkg/__init__.py");
    files.write("src/pkg/mod.py");
    const auto stub = files.write("src/pkg/mod.pyi", "def actual() -> int: ...\n");
    const auto initializer = files.write("src/second/__init__.pyi");
    files.write("src/namespace/child.py");
    files.write("elsewhere/hidden.py");
    Session session; session.root = files.root; session.snapshot = 3;
    const auto uri = document_file_uri(source);
    session.documents[uri] = {{"languageId", "python"}, {"version", 1}, {"text", "import pkg.mod\n"}};
    session.configuration = {{"python", {{"searchPaths", Json::array({"src"})}}}};
    require(tsp_request(session, "typeServer/getPythonSearchPaths", {{"fromUri", uri}, {"snapshot", 3}}) == Json::array({u8(fs::canonical(files.root / "src"))}), "configured roots are exposed by the normal method");
    require(tsp_request(session, "typeServer/resolveImport", import_query(session, uri, Json::array({"pkg", "mod"}))) == document_file_uri(stub), "local stub has priority over the matching implementation module");
    require(tsp_request(session, "typeServer/resolveImport", import_query(session, uri, Json::array({"second"}))) == document_file_uri(initializer), "package initializer is an actual resolvable module");
    require(tsp_request(session, "typeServer/resolveImport", import_query(session, uri, Json::array({"mod"}), 1)) == document_file_uri(stub), "relative imports use the actual package containing the source");
    require(tsp_request(session, "typeServer/resolveImport", import_query(session, uri, Json::array(), 1)) == document_file_uri(files.root / "src/pkg/__init__.py"), "empty relative name denotes the containing package");
    require(tsp_request(session, "typeServer/resolveImport", import_query(session, uri, Json::array({"mod"}), 2)).is_null(), "relative imports cannot ascend beyond the configured package root");
    require(tsp_request(session, "typeServer/resolveImport", import_query(session, uri, Json::array({"namespace", "child"}))).is_null(), "namespace packages stay unavailable in the declared regular-package subset");
    require(tsp_request(session, "typeServer/resolveImport", import_query(session, uri, Json::array({"hidden"}))).is_null(), "unconfigured directories do not become automatic search roots");
    bool rejected = false;
    try { tsp_request(session, "typeServer/resolveImport", import_query(session, uri, Json::array({"..", "elsewhere", "hidden"}))); }
    catch (const RpcFault& fault) { rejected = fault.code == -32602; }
    require(rejected, "module name parts cannot become path traversal");
    session.facts = {{"imports", {{uri, {{"pkg.mod", "file:///explicit/provider.pyi"}}}}}};
    require(tsp_request(session, "typeServer/resolveImport", import_query(session, uri, Json::array({"pkg", "mod"}))) == "file:///explicit/provider.pyi", "explicit provider mappings retain precedence");
    session.facts = Json::object(); session.configuration = Json::object();
    require(tsp_request(session, "typeServer/getPythonSearchPaths", {{"fromUri", uri}}).is_null(), "default server grants no implicit Python environment paths");
}); }
