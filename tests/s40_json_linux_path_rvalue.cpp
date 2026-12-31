// SPDX-License-Identifier: Apache-2.0
#include <cx/json_linux_path.hpp>
int main(){
    const auto& bytes=cx::detail::json_linux_path::path_bytes(std::filesystem::path("temporary"));
    return static_cast<int>(bytes.size());
}
