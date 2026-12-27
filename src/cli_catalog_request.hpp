// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace cx::cli {
// The returned views borrow the live request owners only until Catalog
// synchronously copies its command/group selection at construction.
inline std::string_view catalog_command_request(const std::vector<std::string>& args,
                                                bool root_discovery,bool version_request,
                                                const std::string& group) {
    if(root_discovery||version_request||!group.empty()||args.size()<2)return {};
    return std::string_view(args[1].data(),args[1].size());
}
inline std::string_view catalog_group_request(const std::string& group) {
    return std::string_view(group.data(),group.size());
}
} // namespace cx::cli
