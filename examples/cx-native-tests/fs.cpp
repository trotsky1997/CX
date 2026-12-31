// SPDX-License-Identifier: Apache-2.0
#include <cx/fs.hpp>
#include <cx/fs/ref.hpp>
#include <cx/fs/tree.hpp>
#include <cx/fs/write.hpp>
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

CX_TEST("fs", "local_file_io") {
    auto& context = cx::test::current_context();
    auto parent = cx::Path::native(stdfs::current_path());
    CX_REQUIRE(parent);
    FilesystemFixture fixture(*parent);
    fixture.set_up(context);
    const auto directory = fixture.directory().native();
    const auto file = directory / "message.txt";
    CX_REQUIRE(stdfs::is_directory(directory));
    auto& owned = fixture.make_file(context, "owned");
    const auto owned_path = owned.path().native();
    auto written = cx::fs::write_text(owned.path(), "native text");
    CX_REQUIRE(written);
    CX_CHECK(written->accepted == 11);
    auto ref = cx::fs::file(owned.path());
    auto payload = ref.text();
    CX_REQUIRE(payload);
    CX_CHECK(payload->utf8() == "native text");
    std::cout << "cx-write:" << written->accepted << ";cx-read:" << payload->utf8() << ";";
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
        std::cout << "stdio:" << contents.size() << ":" << contents << ";";
    }
    std::error_code ec;
    CX_CHECK(stdfs::remove(file, ec));
    CX_CHECK(!ec);
    fixture.tear_down(context);
    const bool directory_exists = stdfs::exists(directory, ec);
    CX_CHECK(!directory_exists);
    CX_CHECK(!ec);
    const bool owned_exists = stdfs::exists(owned_path, ec);
    CX_CHECK(!owned_exists);
    CX_CHECK(!ec);
    std::cout << "cleanup:" << directory_exists << "," << owned_exists << ";";
}

CX_TEST("fs", "path_errors") {
    auto& context = cx::test::current_context();
    auto parent = cx::Path::native(stdfs::current_path());
    CX_REQUIRE(parent);
    FilesystemFixture fixture(*parent);
    fixture.set_up(context);
    const auto directory = fixture.directory().native();
    const auto missing = directory / "missing" / "file.txt";
    std::error_code ec;
    const auto status = stdfs::status(missing, ec);
    CX_CHECK(status.type() == stdfs::file_type::not_found);
    CX_CHECK(ec == std::errc::no_such_file_or_directory);
    auto path = cx::Path::native(missing);
    CX_REQUIRE(path);
    auto missing_ref = cx::fs::file(*path);
    auto read = missing_ref.text();
    CX_REQUIRE(!read);
    CX_CHECK(read.error().kind() == cx::fs::ContentErrorCode::open_failed);
    auto write = cx::fs::write_text(*path, "not written");
    CX_REQUIRE(!write);
    CX_CHECK(write.error().reason == cx::fs::FileWriteFailure::open_failed);
    CX_CHECK(!write.error().targetMayHaveChanged);
    std::cout << "missing:" << (ec == std::errc::no_such_file_or_directory)
              << ";read-open:" << (read.error().kind() == cx::fs::ContentErrorCode::open_failed)
              << ";write-open:" << (write.error().reason == cx::fs::FileWriteFailure::open_failed)
              << ";changed:" << write.error().targetMayHaveChanged << ";";
    {
        std::ofstream out(missing, std::ios::binary);
        CX_CHECK(!out.is_open());
        CX_CHECK(out.fail());
    }
    ec.clear();
    CX_CHECK(!stdfs::exists(missing, ec));
    CX_CHECK(!ec);
    fixture.tear_down(context);
    const bool exists = stdfs::exists(directory, ec);
    CX_CHECK(!exists);
    CX_CHECK(!ec);
    std::cout << "cleanup:" << exists << ";";
}

CX_TEST("fs", "local_tree_copy_uses_typed_file_copy") {
    auto& context = cx::test::current_context();
    auto parent = cx::Path::native(stdfs::current_path());
    CX_REQUIRE(parent);
    FilesystemFixture fixture(*parent);
    fixture.set_up(context);
    const auto directory = fixture.directory().native();
    const auto input = directory / "source";
    const auto output = directory / "destination";
    const auto missing = directory / "missing";
    // All paths are caller-owned, new, and confined to this fixture.
    CX_REQUIRE(stdfs::create_directory(input));
    auto source = cx::Path::native(input);
    auto dest = cx::Path::native(output);
    auto absent = cx::Path::native(missing);
    auto file = cx::Path::native(input / "payload.txt");
    auto target = cx::Path::native(output / "payload.txt");
    CX_REQUIRE(source && dest && absent && file && target);
    auto written = cx::fs::write_text(*file, "copy data");
    CX_REQUIRE(written);
    auto copied = cx::fs::copy_tree(*source, *dest);
    CX_REQUIRE(copied);
    CX_CHECK(copied->files_copied == 1 && copied->directories_created == 1);
    CX_CHECK(copied->entries_copied == 1 && copied->bytes_copied == 9);
    auto ref = cx::fs::file(*target);
    auto content = ref.text();
    CX_REQUIRE(content);
    CX_CHECK(content->utf8() == "copy data");
    auto bad = cx::fs::copy_tree(*absent, *dest);
    CX_REQUIRE(!bad);
    CX_CHECK(bad.error().reason == cx::fs::TreeCopyFailure::source_status);
    CX_REQUIRE(bad.error().filesystemCause);
    CX_CHECK(bad.error().filesystemCause->code() == std::errc::no_such_file_or_directory);
    CX_CHECK(bad.error().filesystemCause->path1() == missing);
    std::cout << "tree:" << copied->files_copied << "," << copied->directories_created
              << "," << copied->entries_copied << "," << copied->bytes_copied
              << ";data:" << content->utf8() << ";missing:" << bad.error().code()
              << ";native-error:" << (bad.error().filesystemCause->code() == std::errc::no_such_file_or_directory)
              << ";";
    CX_CHECK(stdfs::remove(input / "payload.txt"));
    CX_CHECK(stdfs::remove(output / "payload.txt"));
    CX_CHECK(stdfs::remove(input));
    CX_CHECK(stdfs::remove(output));
    fixture.tear_down(context);
    CX_CHECK(!stdfs::exists(directory));
    std::cout << "cleanup:" << stdfs::exists(directory) << ";";
}

} // namespace

int main(int argc, char** argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
