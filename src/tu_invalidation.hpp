// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <nlohmann/json.hpp>
namespace cx {
// Compare the inputs the existing scanner/graph actually used. Receipt metadata
// explains a decision, it never authorizes reuse or computes an additional hash.
inline nlohmann::json tu_changes(const nlohmann::json& old,
                                  const nlohmann::json& now) {
    using J=nlohmann::json;
    if(!old.is_object() || !old.contains("local") || !old.contains("modules") ||
       !old["modules"].is_object())
        return {{"known",false},{"localChanged",nullptr},{"changedImports",J::array()}};
    J changed=J::array();
    for(const auto& [name,key]:now.at("modules").items())
        if(!old["modules"].contains(name)||old["modules"][name]!=key)changed.push_back(name);
    for(const auto& [name,key]:old["modules"].items())
        if(!now.at("modules").contains(name))changed.push_back(name);
    return {{"known",true},{"localChanged",old["local"]!=now.at("local")},{"changedImports",changed}};
}
}
