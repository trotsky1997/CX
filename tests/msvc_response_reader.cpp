// SPDX-License-Identifier: Apache-2.0
#include "../src/msvc_response_reader.hpp"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

namespace {
using namespace cx::msvc;
namespace fs = std::filesystem;
using Args = std::vector<std::string>;

void expect_error(ResponseErrorCode code, const std::function<void()>& action) {
    bool caught = false;
    try {
        action();
    } catch (const ResponseError& e) {
        caught = true;
        assert(e.code() == code);
    }
    assert(caught);
}

struct TempDirectory {
    fs::path root;
    TempDirectory() {
        std::random_device random;
        const auto base = fs::temp_directory_path();
        for (unsigned i = 0; i < 100; ++i) {
            const auto candidate = base / ("cx-response-test-" + std::to_string(random()));
            std::error_code ec;
            if (fs::create_directory(candidate, ec)) { root = candidate; return; }
        }
        throw std::runtime_error("Cannot create test directory");
    }
    ~TempDirectory() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    void write(const fs::path& name, const std::string& data) const {
        std::ofstream out(root / name, std::ios::binary | std::ios::trunc);
        assert(out);
        out.write(data.data(), static_cast<std::streamsize>(data.size()));
        out.close();
        assert(out);
    }
};

void test_parsing() {
    assert(parse_msvc_response("").empty());
    assert(parse_msvc_response(" \t\r\n").empty());
    assert((parse_msvc_response("/c \"a b.cpp\" /DNAME=1\r\n\"\"\tend") ==
            Args{"/c", "a b.cpp", "/DNAME=1", "", "end"}));
    assert((parse_msvc_response("ab\" c\"de x\\y") == Args{"ab cde", "x\\y"}));
    assert((parse_msvc_response(R"("a""b" x\"y)") == Args{"a\"b", "x\"y"}));
    assert((parse_msvc_response(R"("C:\dir with space\\" tail)") ==
            Args{"C:\\dir with space\\", "tail"}));
    assert((parse_msvc_response(R"(a\\\"b)") == Args{"a\\\"b"}));
    assert((parse_msvc_response(std::string("\xef\xbb\xbf") + "\xe2\x82\xac") ==
            Args{"\xe2\x82\xac"}));
    const std::string utf16("\xff\xfe\x22\x00\x41\x00\x20\x00\x3d\xd8\x00\xde\x22\x00", 14);
    assert((parse_msvc_response(utf16) == Args{"A \xf0\x9f\x98\x80"}));
    expect_error(ResponseErrorCode::syntax, [] { parse_msvc_response("\"unfinished"); });
    expect_error(ResponseErrorCode::syntax, [] { parse_msvc_response(std::string("a\0b", 3)); });
    expect_error(ResponseErrorCode::encoding, [] { parse_msvc_response("\xc0\xaf"); });
    expect_error(ResponseErrorCode::encoding, [] { parse_msvc_response("\xed\xa0\x80"); });
    expect_error(ResponseErrorCode::encoding, [] { parse_msvc_response("\xf0\x9f"); });
    expect_error(ResponseErrorCode::encoding, [] { parse_msvc_response("\xfe\xff"); });
    expect_error(ResponseErrorCode::encoding, [] {
        parse_msvc_response(std::string("\xff\xfe\x41", 3));
    });
    expect_error(ResponseErrorCode::encoding, [] {
        parse_msvc_response(std::string("\xff\xfe\x00\xd8", 4));
    });
    expect_error(ResponseErrorCode::encoding, [] {
        parse_msvc_response(std::string("\xff\xfe\x00\xdc", 4));
    });
    expect_error(ResponseErrorCode::syntax, [] {
        parse_msvc_response(std::string("\xff\xfe\x41\x00\x00\x00", 6));
    });
}

void test_expansion() {
    TempDirectory temp;
    temp.write("outer.rsp", "/c @inner.rsp /Zs");
    temp.write("inner.rsp", "\"file name.cpp\" /DVALUE=1");
    temp.write("cycle.rsp", "@cycle.rsp");
    temp.write("broken.rsp", "\"bad");
    temp.write("empty.rsp", "");
    temp.write("a.rsp", "@b.rsp");
    temp.write("b.rsp", "@a.rsp");
    const ResponsePathResolver resolve = [&](std::string_view name, const Path& parent) -> Path {
        const auto base = parent.empty() ? temp.root : parent.parent_path();
        return base / fs::u8path(name.begin(), name.end());
    };
    assert((read_msvc_response(temp.root / "inner.rsp") == Args{"file name.cpp", "/DVALUE=1"}));
    const Args original{"cl", "@outer.rsp", "@empty.rsp", "@inner.rsp"};
    assert((expand_msvc_responses(original, resolve) ==
            Args{"cl", "/c", "file name.cpp", "/DVALUE=1", "/Zs", "file name.cpp", "/DVALUE=1"}));
    assert((original == Args{"cl", "@outer.rsp", "@empty.rsp", "@inner.rsp"}));
    expect_error(ResponseErrorCode::cycle, [&] { expand_msvc_responses({"@cycle.rsp"}, resolve); });
    expect_error(ResponseErrorCode::cycle, [&] { expand_msvc_responses({"@a.rsp"}, resolve); });
    expect_error(ResponseErrorCode::syntax, [&] { expand_msvc_responses({"@broken.rsp"}, resolve); });
    expect_error(ResponseErrorCode::path, [&] { expand_msvc_responses({"@missing.rsp"}, resolve); });
    expect_error(ResponseErrorCode::path, [&] { expand_msvc_responses({"@"}, resolve); });
    expect_error(ResponseErrorCode::io, [&] { read_msvc_response(temp.root / "missing.rsp"); });
    expect_error(ResponseErrorCode::limit, [&] { read_msvc_response(temp.root / "inner.rsp", 2); });
    ResponseLimits limits;
    limits.max_depth = 1;
    expect_error(ResponseErrorCode::depth, [&] { expand_msvc_responses({"@outer.rsp"}, resolve, limits); });
    limits.max_depth = 16;
    limits.max_files = 1;
    expect_error(ResponseErrorCode::limit, [&] { expand_msvc_responses({"@outer.rsp"}, resolve, limits); });
    limits = ResponseLimits{};
    limits.max_total_bytes = 15;
    expect_error(ResponseErrorCode::limit, [&] { expand_msvc_responses({"@outer.rsp"}, resolve, limits); });
    limits = ResponseLimits{};
    limits.max_arguments = 1;
    expect_error(ResponseErrorCode::limit, [&] { expand_msvc_responses({"a", "b"}, resolve, limits); });
    limits = ResponseLimits{};
    limits.max_argument_bytes = 3;
    expect_error(ResponseErrorCode::limit, [&] { expand_msvc_responses({"abcd"}, resolve, limits); });
    limits = ResponseLimits{};
    limits.max_depth = 65;
    expect_error(ResponseErrorCode::limit, [&] { expand_msvc_responses({}, resolve, limits); });
}
} // namespace

int main() {
    test_parsing();
    test_expansion();
}
