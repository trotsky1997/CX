import cx.core;
import cx.fs;

#include <array>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <string_view>

namespace {

int fail(const char *message) {
    std::fprintf(stderr, "core_fs_module: %s\n", message);
    return 1;
}

} // namespace

int main(int argc, char **argv) {
    if (argc != 2)
        return fail("expected one existing directory path as the temporary-directory parent");

    auto parent = cx::Path::from_utf8(std::string_view(argv[1]));
    if (!parent)
        return fail("could not validate temporary-directory parent path");

    auto temporary = cx::fs::TemporaryDirectory::create(*parent, "cx-core-fs-test");
    if (!temporary)
        return fail("could not create test-owned temporary directory");

    auto leaf = cx::Path::from_utf8("sample.txt");
    if (!leaf)
        return fail("could not construct file name");
    auto path = temporary->path().join(*leaf);
    if (!path)
        return fail("could not join file name to temporary directory");

    auto text = cx::Text::from_utf8("first line\n");
    if (!text)
        return fail("could not construct UTF-8 Text value");

    auto writer_result = cx::fs::open_write(*path, cx::fs::WriteMode::create_new);
    if (!writer_result)
        return fail("could not exclusively create test file");
    cx::fs::File writer = std::move(*writer_result);
    const std::string_view initial = "first line\n";
    auto written = writer.write_some(cx::Bytes{
        reinterpret_cast<const std::byte *>(initial.data()), initial.size()});
    if (!written || *written != initial.size())
        return fail("initial write did not accept all bytes");
    auto flushed = writer.flush();
    if (!flushed)
        return fail("flush failed");
    auto closed = writer.close();
    if (!closed)
        return fail("writer close failed");

    auto duplicate = cx::fs::open_write(*path, cx::fs::WriteMode::create_new);
    if (duplicate || duplicate.error().kind() != cx::fs::FileErrorCode::open_failed)
        return fail("exclusive create did not report an existing target");

    auto appender_result = cx::fs::open_write(*path, cx::fs::WriteMode::append);
    if (!appender_result)
        return fail("could not open file for append");
    cx::fs::File appender = std::move(*appender_result);
    const std::string_view addition = "second line\n";
    auto appended = appender.write_some(cx::Bytes{
        reinterpret_cast<const std::byte *>(addition.data()), addition.size()});
    if (!appended || *appended != addition.size())
        return fail("append did not accept all bytes");
    if (!appender.flush() || !appender.close())
        return fail("append flush or close failed");

    auto reader_result = cx::fs::open_read(*path);
    if (!reader_result)
        return fail("could not open file for reading");
    cx::fs::File reader = std::move(*reader_result);
    std::array<std::byte, 64> buffer{};
    auto first_read = reader.read_some(cx::MutableBytes{buffer});
    if (!first_read || first_read->count != initial.size() + addition.size() || first_read->eof)
        return fail("unexpected first read count or EOF state");
    auto eof_read = reader.read_some(cx::MutableBytes{buffer});
    if (!eof_read || eof_read->count != 0 || !eof_read->eof)
        return fail("end of file was not reported on the follow-up read");
    auto repeated_eof = reader.read_some(cx::MutableBytes{buffer});
    if (!repeated_eof || repeated_eof->count != 0 || !repeated_eof->eof)
        return fail("EOF state was not retained");
    auto reader_closed = reader.close();
    if (!reader_closed)
        return fail("reader close failed");

    auto content = cx::fs::file(*path).text();
    if (!content)
        return fail("FileRef text read failed");

    auto missing_leaf = cx::Path::from_utf8("missing.txt");
    if (!missing_leaf)
        return fail("could not construct missing file name");
    auto missing_path = temporary->path().join(*missing_leaf);
    if (!missing_path)
        return fail("could not join missing file name");
    auto missing = cx::fs::open_read(*missing_path);
    if (missing || missing.error().kind() != cx::fs::FileErrorCode::open_failed)
        return fail("missing-file read did not report open failure");
    auto missing_content = cx::fs::file(*missing_path).bytes();
    if (missing_content || missing_content.error().kind() != cx::fs::ContentErrorCode::open_failed)
        return fail("FileRef did not report missing-file open failure");

    auto removed_file = std::filesystem::remove(path->native());
    if (!removed_file)
        return fail("could not remove test file");
    auto removed_directory = temporary->remove();
    if (!removed_directory)
        return fail("could not remove test-owned temporary directory");
    return 0;
}
