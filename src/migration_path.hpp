// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#ifdef _WIN32
#include <windows.h>
#endif

namespace cx::migration {
// Compare by native host conventions. Keep original spelling in the report.
inline string migration_path_key(const string &name,
                                 [[maybe_unused]] const char *error_code = "migration-path") {
#ifdef _WIN32
    auto src = path(name).native();
    if (src.empty())
        return {};
    int size = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, src.data(), int(src.size()),
                             nullptr, 0, nullptr, nullptr, 0);
    std::wstring key(size, L'\0');
    if (!size || LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, src.data(), int(src.size()),
                               key.data(), size, nullptr, nullptr, 0) != size)
        fail(error_code, "cannot compare Windows file names");
    return u8(Path(key));
#else
    return name;
#endif
}
} // namespace cx::migration
