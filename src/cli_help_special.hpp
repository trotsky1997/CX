// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <string>
#include <vector>

namespace cx::cli {
enum class HelpSpecial { none, catalog, all };
// Only these exact singleton paths are special help requests.
inline HelpSpecial classify_help_special(const std::vector<std::string>& path) {
    if(path.size()!=1)return HelpSpecial::none;
    if(path.front()=="--format=json-v2")return HelpSpecial::catalog;
    if(path.front()=="--all")return HelpSpecial::all;
    return HelpSpecial::none;
}
} // namespace cx::cli
