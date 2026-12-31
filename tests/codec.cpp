// SPDX-License-Identifier: Apache-2.0
#include "codec.hpp"
#include <iostream>
#include "digest.hpp"
#include <algorithm>
#include <array>
#include <fstream>

// Keep this known-answer harness independent of either process backend.
std::string cx::u8(const Path &p) { return p.string(); }

// A source that never ends, with a deterministic guard against reading more
// than the promised bytes plus the single EOF probe. No writer timing needed.
struct GrowingInput final : std::streambuf {
    size_t read = 0, allowance;
    explicit GrowingInput(size_t limit) : allowance(limit) {}
    std::streamsize xsgetn(char *out, std::streamsize count) override {
        read += static_cast<size_t>(count);
        if (read > allowance)
            throw std::runtime_error("unbounded digest read");
        std::fill_n(out, count, 'x');
        return count;
    }
    int_type underflow() override {
        if (++read > allowance)
            throw std::runtime_error("unbounded digest EOF probe");
        return traits_type::to_int_type('x');
    }
};

int main(int argc, char **argv) {
    using namespace cx;
    constexpr std::array<std::string_view, 7> samples = {"",         "Zg==",     "Zm8=",    "Zm9v",
                                                         "Zm9vYg==", "Zm9vYmE=", "Zm9vYmFy"};
    for (size_t i = 0; i < samples.size(); ++i) {
        auto input = std::string_view("foobar").substr(0, i);
        if (base64(input) != samples[i] || unbase64(samples[i], i) != input)
            return 1;
        if (i && unbase64(samples[i], i - 1))
            return 2;
    }
    for (auto s : {"!", "aA=", "aA", "AA=A", "AAA==", "AA=A====", "AA\n=", "A===", "====",
                   "AAA\377", "Zh==", "Zm9=", "Zg==ZZ==", "YQ==\r\n", "+-__"}) {
        if (unbase64(s, 64))
            return 3;
    }
    if (unbase64(std::string_view("\0AAA", 4), 16))
        return 4;
    if (argc != 2)
        return 5;
    std::ifstream stream(argv[1], std::ios::binary);
    string bytes{std::istreambuf_iterator<char>(stream), {}};
    if (!stream || unbase64(base64(bytes), bytes.size()) != bytes)
        return 6;
    if (hash(bytes) != file_hash(argv[1]))
        return 7;
    if (bounded_file_hash(argv[1], bytes.size()) != hash(bytes))
        return 8;
    for (auto expected :
         {uint64_t(bytes.size() + 1), uint64_t(bytes.empty() ? 1 : bytes.size() - 1)}) {
        bool rejected = false;
        try {
            (void)bounded_file_hash(argv[1], expected);
        } catch (const internal::Failure &error) {
            rejected = error.code == "read";
        }
        if (!rejected)
            return 9;
    }
    for (size_t expected : {size_t(0), size_t(65536)}) {
        GrowingInput buffer(expected + 1);
        std::istream stream(&buffer);
        bool rejected = false;
        try {
            (void)bounded_digest(stream, Digest::sha256, expected);
        } catch (const internal::Failure &error) {
            rejected = error.code == "read";
        }
        if (!rejected || buffer.read != expected + 1)
            return 10;
    }
    for (auto algorithm : {Digest::sha256, Digest::sha384, Digest::sha512}) {
        auto raw = file_digest(argv[1], algorithm);
        std::cout << hex_bytes(raw) << ' ' << base64(raw) << '\n';
    }
}
