// SPDX-License-Identifier: Apache-2.0
#include "msvc_header_units.hpp"

#include <algorithm>
#include <cctype>
#include <functional>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace cx::msvc {
namespace {

[[noreturn]] void header_unit_error(const std::string& message) {
  cx::fail("native-graph-invalid", message);
}

std::string required_string(const Json& value, const char* key,
                            const std::string& context) {
  if (!value.is_object() || !value.contains(key) || !value.at(key).is_string())
    header_unit_error(context + " requires string field '" + key + "'");
  return value.at(key).get<std::string>();
}

std::string safe_component(const std::string& name) {
  std::string result;
  for (const unsigned char ch : name) {
    if (std::isalnum(ch) || ch == '_' || ch == '-') result.push_back(static_cast<char>(ch));
    else result.push_back('_');
  }
  return result.empty() ? "unit" : result;
}

} // namespace

Json header_unit_actions(const Json& units, const Path& output_directory) {
  if (!units.is_array()) header_unit_error("header units must be an array");
  struct Unit {
    std::string name;
    std::string kind;
    std::string header;
    std::vector<std::string> imports;
    Path ifc;
    Path object;
  };
  std::vector<Unit> declarations;
  std::map<std::string, std::size_t> by_name;
  std::set<std::string> outputs;
  const Path owned_directory = (output_directory / "header-units").lexically_normal();

  for (const auto& declaration : units) {
    const auto name = required_string(declaration, "name", "header unit");
    const auto kind = required_string(declaration, "kind", "header unit " + name);
    const auto header = required_string(declaration, "header", "header unit " + name);
    if (name.empty() || header.empty()) header_unit_error("header unit name and header must not be empty");
    if (kind != "quote" && kind != "angle")
      header_unit_error("header unit " + name + " kind must be quote or angle");
    if (by_name.contains(name)) header_unit_error("duplicate header unit name: " + name);

    std::vector<std::string> imports;
    const auto import_field = declaration.find("imports");
    if (import_field != declaration.end()) {
      if (!import_field->is_array()) header_unit_error("header unit " + name + " imports must be an array");
      std::set<std::string> unique;
      for (const auto& imported : *import_field) {
        if (!imported.is_string() || imported.get<std::string>().empty() ||
            !unique.insert(imported.get<std::string>()).second)
          header_unit_error("header unit " + name + " imports must contain unique non-empty names");
        imports.push_back(imported.get<std::string>());
      }
    }

    const auto stem = safe_component(name);
    const auto ifc = (owned_directory / (stem + ".ifc")).lexically_normal();
    const auto object = (owned_directory / (stem + ".obj")).lexically_normal();
    auto claim = [&](const Path& path) {
      auto key = u8(path);
      std::transform(key.begin(), key.end(), key.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
      });
      if (!outputs.insert(key).second)
        header_unit_error("header unit output path collision: " + u8(path));
    };
    claim(ifc);
    claim(object);
    by_name.emplace(name, declarations.size());
    declarations.push_back({name, kind, header, std::move(imports), ifc, object});
  }

  std::vector<unsigned char> state(declarations.size(), 0);
  std::vector<std::size_t> order;
  std::function<void(std::size_t)> visit = [&](std::size_t index) {
    if (state[index] == 1) header_unit_error("header unit import cycle includes " + declarations[index].name);
    if (state[index] == 2) return;
    state[index] = 1;
    for (const auto& name : declarations[index].imports) {
      const auto found = by_name.find(name);
      if (found == by_name.end())
        header_unit_error("header unit " + declarations[index].name + " imports missing unit " + name);
      visit(found->second);
    }
    state[index] = 2;
    order.push_back(index);
  };
  for (std::size_t i = 0; i < declarations.size(); ++i) visit(i);

  Json actions = Json::array();
  for (const auto index : order) {
    const auto& unit = declarations[index];
    Json arguments = Json::array({"/nologo", "/c", "/exportHeader",
                                  "/headerName:" + unit.kind,
                                  "/ifcOutput", u8(unit.ifc), "/Fo", u8(unit.object), unit.header});
    Json inputs = Json::array({unit.header});
    for (const auto& name : unit.imports) {
      const auto& imported = declarations.at(by_name.at(name));
      arguments.push_back("/headerUnit:" + imported.kind);
      arguments.push_back(imported.header + "=" + u8(imported.ifc));
      inputs.push_back(u8(imported.ifc));
    }
    actions.push_back({
        {"kind", "compile"}, {"tool", "cl"}, {"arguments", arguments},
        {"inputs", inputs}, {"outputs", Json::array({u8(unit.ifc), u8(unit.object)})},
        {"metadata", {{"headerUnit", unit.name}, {"header", unit.header},
                       {"ifc", u8(unit.ifc)}, {"object", u8(unit.object)}}}});
  }
  return actions;
}

Json header_unit_plan(const Json& toolchain, const Json& request) {
  if (toolchain.value("format", std::string{}) != "cx-msvc-toolchain/1" ||
      toolchain.value("family", std::string{}) != "msvc") header_unit_error("header units require an MSVC toolchain");
  int major = 0, minor = 0; char dot = 0;
  std::istringstream version(required_string(toolchain, "toolsetVersion", "MSVC toolchain"));
  version >> major >> dot >> minor;
  if (dot != '.' || major < 14 || (major == 14 && minor < 29) ||
      !toolchain.value("capabilities", Json::object()).value("headerUnits", true))
    header_unit_error("header units require an explicitly selected MSVC 14.29 or newer toolset");
  const auto directory = fs::absolute(path(required_string(request, "directory", "header unit request"))).lexically_normal();
  auto absolute = [&](const std::string& value) {
    const auto input = path(value); return u8(fs::absolute(input.is_absolute() ? input : directory/input).lexically_normal());
  };
  const auto runtime = request.value("runtime", std::string("MD"));
  const auto configuration = required_string(request, "configuration", "header unit request");
  const auto standard = request.value("standard", Json(20));
  if ((standard.is_number_integer() && standard.get<int>() < 20) ||
      (!standard.is_number_integer() && standard != Json("latest"))) header_unit_error("header units require C++20 or newer");
  if (runtime != "MD" && runtime != "MDd" && runtime != "MT" && runtime != "MTd") header_unit_error("invalid header-unit CRT runtime");
  Json identity{{"family", "msvc"}, {"target", toolchain.at("target")}, {"toolsetVersion", toolchain.at("toolsetVersion")},
      {"sdkVersion", toolchain.at("sdkVersion")}, {"runtime", runtime}, {"configuration", configuration}, {"standard", standard}};
  auto scoped = path(absolute(required_string(request, "outputDirectory", "header unit request")));
  for (const char* field : {"toolsetVersion", "sdkVersion", "target", "runtime", "configuration"}) {
    const auto value = identity.at(field).get<std::string>();
    if (value.empty() || value == "." || value == ".." ||
        !std::all_of(value.begin(), value.end(), [](unsigned char c) { return std::isalnum(c) || c == '.' || c == '_' || c == '-'; }))
      header_unit_error("invalid header-unit ABI output component");
    scoped /= path(value);
  }
  scoped /= standard == Json("latest") ? "latest" : "cxx" + std::to_string(standard.get<int>());
  if (!request.contains("units") || !request.at("units").is_array()) header_unit_error("header unit request requires units");
  const auto skeleton = header_unit_actions(request.at("units"), scoped);
  std::map<std::string, Json> declarations, exports_by_name;
  for (const auto& declaration : request.at("units")) declarations[declaration.at("name").get<std::string>()] = declaration;
  Json actions = Json::array(), units = Json::array(), exports = Json::array();
  for (const auto& item : skeleton) {
    const auto name = item.at("metadata").at("headerUnit").get<std::string>();
    const auto& declaration = declarations.at(name);
    const auto kind = declaration.at("kind").get<std::string>();
    const auto header = declaration.at("header").get<std::string>();
    if (header.find_first_of("\r\n\"<>=") != std::string::npos || header.find('\0') != std::string::npos)
      header_unit_error("header unit " + name + " requires an unquoted logical spelling");
    if (kind == "angle" && !declaration.contains("path")) header_unit_error("angle header unit " + name + " requires an explicit physical path");
    const auto physical = absolute(declaration.value("path", header));
    if (physical.find_first_of("\r\n=") != std::string::npos || physical.find('\0') != std::string::npos)
      header_unit_error("header unit " + name + " has an unrepresentable physical path");
    auto unit = request.value("unitTemplate", Json::object());
    if (!unit.is_object()) header_unit_error("header unit unitTemplate must be an object");
    for (const char* field : {"pch", "module", "pdb", "dependencyFile", "sourceName"}) unit.erase(field);
    unit["directory"] = u8(directory); unit["source"] = physical; unit["language"] = "c++";
    unit["object"] = item.at("metadata").at("object"); unit["runtime"] = runtime;
    unit["configuration"] = configuration; unit["standard"] = standard; unit["syntaxOnly"] = false;
    unit["headerUnit"] = {{"name", name}, {"kind", kind}, {"header", header}, {"path", physical}, {"ifc", item.at("metadata").at("ifc")}};
    unit["module"] = {{"interface", false}, {"headerUnits", Json::array()}};
    std::set<std::string> inherited;
    auto add_import = [&](auto&& self, const std::string& imported) -> void {
      if (!inherited.insert(imported).second) return;
      const auto& material = exports_by_name.at(imported);
      for (const auto& dependency : material.at("imports")) self(self, dependency.template get<std::string>());
      unit["module"]["headerUnits"].push_back(material);
    };
    for (const auto& imported : declaration.value("imports", Json::array())) add_import(add_import, imported.get<std::string>());
    unit["modulePrerequisite"] = request.value("syntaxOnly", false);
    if (toolchain.value("capabilities", Json::object()).value("sourceDependencies", false)) {
      auto dependencies = path(unit.at("object").get<std::string>()); dependencies.replace_extension(".deps.json"); unit["dependencyFile"] = u8(dependencies);
    }
    auto action = compile_action(toolchain, unit);
    action["metadata"]["headerUnitName"] = name;
    action["metadata"]["moduleUnitId"] = "@header:" + name;
    actions.push_back(std::move(action)); units.push_back(unit);
    Json material = unit.at("headerUnit"); material["object"] = unit.at("object"); material["abi"] = identity;
    material["imports"] = declaration.value("imports", Json::array());
    exports_by_name[name] = material; exports.push_back(std::move(material));
  }
  return {{"format", "cx-msvc-header-unit-plan/1"}, {"identity", identity}, {"actions", actions}, {"units", units}, {"exports", exports}};
}

} // namespace cx::msvc
