// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cx {
// Match the *effective* canonical C++ edition passed to the actual native
// compile. The project's selected edition is the generated -std argument;
// conflicting or opaque alternative edition switches cannot silently
// replace it with something that happens to produce a report.
inline bool native_supported_edition(int edition) {
    switch(edition){case 11:case 14:case 17:case 20:case 23:case 26:case 29:return true;default:return false;}
}
inline std::optional<int> native_edition_argument(const std::vector<std::string>& args) {
    std::optional<int> edition;
    for(const auto& arg:args){
        if(arg=="-std" || arg=="--std" || arg.starts_with("--std="))return {};
        if(!arg.starts_with("-std="))continue;
        if(edition)return {};
        std::string_view mode(arg.data(),arg.size());mode.remove_prefix(5);
        if(mode.starts_with("c++"))mode.remove_prefix(3);
        else if(mode.starts_with("gnu++"))mode.remove_prefix(5);
        else return {};
        if(mode.size()!=2 || mode[0]<'0' || mode[0]>'9' || mode[1]<'0' || mode[1]>'9')return {};
        const int selected=(mode[0]-'0')*10+(mode[1]-'0');
        if(!native_supported_edition(selected))return {};
        edition=selected;
    }
    return edition;
}
} // namespace cx
