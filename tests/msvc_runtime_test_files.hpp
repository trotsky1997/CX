// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

namespace cx::tests::msvc_files {
struct TempDirectory {
    std::filesystem::path dir;
    TempDirectory() {
        const auto timestamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (unsigned i = 0; i < 100; ++i) {
            auto candidate = std::filesystem::temp_directory_path() /
                ("cx-msvc-runtime-" + std::to_string(timestamp) + "-" + std::to_string(i));
            if (std::filesystem::create_directory(candidate)) {
                dir = std::move(candidate);
                return;
            }
        }
        throw std::runtime_error("cannot create MSVC runtime fixture directory");
    }
    ~TempDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(dir, ignored);
    }
    TempDirectory(const TempDirectory&) = delete;
    TempDirectory& operator=(const TempDirectory&) = delete;
};
inline void put(const std::filesystem::path& file, std::string_view bytes) {
    std::ofstream out(file, std::ios::binary);
    if (!out || !out.write(bytes.data(), static_cast<std::streamsize>(bytes.size())))
        throw std::runtime_error("cannot write MSVC runtime fixture");
}
inline std::string get(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) throw std::runtime_error("cannot read MSVC runtime fixture");
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
}
