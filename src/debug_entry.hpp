// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif
namespace cx::debug::detail {
inline Strings component_arguments(int argc, char** argv) {
#ifdef _WIN32
    (void)argc; (void)argv;
    windows_environment();
    int count = 0;
    auto wide = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!wide) throw std::runtime_error("cannot read Unicode arguments");
    struct Release { wchar_t** value; ~Release() { LocalFree(value); } } release{wide};
    Strings result;
    for (int i = 0; i < count; ++i) {
        const auto text = std::filesystem::path(wide[i]).u8string();
        result.emplace_back(reinterpret_cast<const char*>(text.data()), text.size());
    }
    return result;
#else
    return Strings(argv, argv + argc);
#endif
}
}
