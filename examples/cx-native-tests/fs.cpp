// SPDX-License-Identifier: Apache-2.0
#include <cx/fs.hpp>
#include <cx/test/temporary.hpp>
#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <system_error>

namespace {
namespace stdfs = std::filesystem;

class FilesystemFixture final : public cx::test::TemporaryFixture {
public:
    explicit FilesystemFixture(cx::Path parent)
        : TemporaryFixture(std::move(parent), "cx-native-fs") {}

    void body(cx::test::Context&) override {}
};

CX_TEST(fs, local_file_io) {
    cx::test::Context context;
    FilesystemFixture fixture(cx::Path(stdfs::current_path().string()));
    fixture.set_up(context);
    const auto directory = stdfs::path(fixture.directory());
    const auto file = directory / "message.txt";
    CX_REQUIRE(stdfs::is_directory(directory));
    {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        CX_REQUIRE(out.is_open());
        out << "hello\nfilesystem\n";
        out.close();
        CX_REQUIRE(!out.fail());
    }
    {
        std::ifstream in(file, std::ios::binary);
        CX_REQUIRE(in.is_open());
        const std::string contents{std::istreambuf_iterator<char>(in),
                                   std::istreambuf_iterator<char>()};
        CX_CHECK(contents == "hello\nfilesystem\n");
        CX_CHECK(!in.bad());
    }
    std::error_code ec;
    CX_CHECK(stdfs::remove(file, ec));
    CX_CHECK(!ec);
    fixture.tear_down(context);
    CX_CHECK(!stdfs::exists(directory, ec));
    CX_CHECK(!ec);
}

CX_TEST(fs, path_errors) {
    cx::test::Context context;
    FilesystemFixture fixture(cx::Path(stdfs::current_path().string()));
    fixture.set_up(context);
    const auto directory = stdfs::path(fixture.directory());
    const auto missing = directory / "missing" / "file.txt";
    std::error_code ec;
    const auto status = stdfs::status(missing, ec);
    CX_CHECK(status.type() == stdfs::file_type::not_found);
    CX_CHECK(ec == std::errc::no_such_file_or_directory);
    {
        std::ofstream out(missing, std::ios::binary);
        CX_CHECK(!out.is_open());
        CX_CHECK(out.fail());
    }
    ec.clear();
    CX_CHECK(!stdfs::exists(missing, ec));
    CX_CHECK(!ec);
    fixture.tear_down(context);
    CX_CHECK(!stdfs::exists(directory, ec));
    CX_CHECK(!ec);
}

} // namespace

int main(int argc, char** argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
