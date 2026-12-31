// SPDX-License-Identifier: Apache-2.0
// Run with a disposable directory. The optional filename selects a single
// externally prepared fixture so a system tracer can count reads on it.
#include "cx.hpp"
#include <fstream>

namespace {
char byte_at(std::size_t i) {
    return static_cast<char>((i * 107U + (i >> 8U)) & 255U);
}

bool verify(const cx::Path &file, std::size_t size) {
    const auto bytes = cx::read(file);
    if (bytes.size() != size)
        return false;
    for (std::size_t i = 0; i != size; ++i)
        if (bytes[i] != byte_at(i))
            return false;
    return true;
}
}

int main(int argc, char **argv) {
    if (argc == 3)
        return verify(cx::path(argv[2]), 262147) ? 0 : 1;
    if (argc != 2)
        return 2;
    const auto base = cx::path(argv[1]);
    const std::size_t sizes[] = {0, 1, 255, 4096, 32767, 32768, 32769, 65535,
                                 65536, 65537, 262147, 1048576, 1048587};
    for (auto n : sizes) {
        const auto file = base / ("binary-" + std::to_string(n));
        std::string data(n, '\0');
        for (std::size_t i = 0; i != n; ++i)
            data[i] = byte_at(i);
        {
            std::ofstream out(file, std::ios::binary);
            out.write(data.data(), static_cast<std::streamsize>(n));
            out.close();
            if (!out)
                return 3;
        }
        if (!verify(file, n))
            return 4;
        std::filesystem::remove(file);
    }
    try {
        (void)cx::read(base / "not-created");
    } catch (const cx::internal::Failure &error) {
        return error.code == "read" ? 0 : 5;
    }
    return 6;
}
