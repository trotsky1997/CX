// SPDX-License-Identifier: Apache-2.0
#include "msvc_response_import.hpp"
#include "msvc_response_reader.hpp"
#include <algorithm>

namespace cx::msvc {
Json import_response_arguments(const Json& arguments, const Path& directory) {
    if (!arguments.is_array()) fail("msvc_response_import", "Response import arguments must be an array");
    Strings values;
    for (const auto& argument : arguments) {
        if (!argument.is_string()) fail("msvc_response_import", "Response import arguments must be strings");
        values.push_back(argument.get<string>());
    }
    const auto base = fs::absolute(directory).lexically_normal();
    Strings files;
    try {
        const auto expanded = expand_msvc_responses(values, [&](std::string_view spelling, const Path& containing) {
            const auto name = path(string(spelling));
            if (name.empty() || (name.has_root_name() && !name.is_absolute()))
                throw ResponseError(ResponseErrorCode::path, "Response path must be absolute or relative without a drive prefix");
            const auto resolved = (name.is_absolute() ? name : (containing.empty() ? base : containing.parent_path()) / name).lexically_normal();
            const auto text = u8(resolved);
            if (std::find(files.begin(), files.end(), text) == files.end()) files.push_back(text);
            return resolved;
        });
        return {{"format", "cx-msvc-response-import/1"}, {"directory", u8(base)}, {"arguments", expanded}, {"files", files}};
    } catch (const ResponseError& error) {
        fail("msvc_response_import", "Cannot import explicit response arguments: " + string(error.what()));
    }
}
}
