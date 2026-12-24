// SPDX-License-Identifier: Apache-2.0
#include <cx/api/files.hpp>
#include <cx/api/test_client.hpp>
#include <cx/api/openapi.hpp>
#include <cx/fs/temporary.hpp>

#include <array>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace cx::api;
template<class T> void require(const T& value) { if (!static_cast<bool>(value)) std::abort(); }
std::vector<std::byte> bytes_of(std::string_view text) {
    std::vector<std::byte> bytes;
    for (const unsigned char ch : text) bytes.push_back(static_cast<std::byte>(ch));
    return bytes;
}
cx::fs::TemporaryFile temporary(const std::vector<std::byte>& bytes) {
    const auto parent = cx::Path::native(std::filesystem::temp_directory_path()); require(parent);
    auto file = cx::fs::TemporaryFile::create(*parent, "cx-api-files"); require(file);
    const auto wrote = cx::io::write_all(file->file(), cx::Bytes(bytes.data(), bytes.size())); require(wrote);
    require(file->file().close());
    return std::move(*file);
}
StreamingFileOptions options(std::size_t chunk = 3, std::size_t maximum = 32) {
    StreamingFileOptions result;
    result.content_type = "application/octet-stream";
    result.chunk_bytes = chunk; result.max_bytes = maximum;
    return result;
}
RouteSpec download_route() {
    RouteSpec route; route.path = "/download"; route.operation_id = "download";
    route.responses.push_back(stream_file_response_spec("application/octet-stream"));
    return route;
}
std::vector<std::byte> collect(StreamingFile& source) {
    std::vector<std::byte> result;
    for (;;) {
        auto chunk = source(); require(chunk);
        if (!chunk->has_value()) return result;
        result.insert(result.end(), (**chunk).begin(), (**chunk).end());
    }
}

void owned_reader_chunk_boundaries_and_eof_close() {
    const std::vector<std::byte> expected{std::byte{0}, std::byte{0x41}, std::byte{0xff},
        std::byte{0x0a}, std::byte{0x7f}, std::byte{0xc3}, std::byte{0xa9}};
    auto fixture = temporary(expected);
    auto opened = cx::fs::open_read(fixture.path()); require(opened);
    auto source = StreamingFile::take(std::move(*opened), 3, 16); require(source);
    require(!opened->is_open() && source->is_open());
    auto first = (*source)(); require(first && first->has_value() && (**first).size() == 3);
    auto second = (*source)(); require(second && second->has_value() && (**second).size() == 3);
    auto third = (*source)(); require(third && third->has_value() && (**third).size() == 1);
    std::vector<std::byte> actual = std::move(**first);
    actual.insert(actual.end(), (**second).begin(), (**second).end());
    actual.insert(actual.end(), (**third).begin(), (**third).end());
    require(actual == expected && source->transferred_bytes() == expected.size());
    const auto end = (*source)(); require(end && !end->has_value() && !source->is_open());
    require(!source->file_error());
    const auto again = (*source)(); require(again && !again->has_value());
    require(fixture.close_and_remove());
}

void exact_limit_probe_and_oversized_error() {
    for (bool oversized : {false, true}) {
        auto fixture = temporary(bytes_of(oversized ? "ABCDE" : "ABCD"));
        auto opened = cx::fs::open_read(fixture.path()); require(opened);
        auto source = StreamingFile::take(std::move(*opened), 2, 4); require(source);
        const auto a = (*source)(); const auto b = (*source)();
        require(a && a->has_value() && (**a) == bytes_of("AB"));
        require(b && b->has_value() && (**b) == bytes_of("CD"));
        const auto end = (*source)();
        require(!source->is_open() && source->transferred_bytes() == 4);
        if (oversized) {
            require(!end && end.error().code == static_cast<int>(StreamingFileErrorCode::byte_limit));
            const auto again = (*source)();
            require(!again && again.error().code == end.error().code && again.error().message == end.error().message);
        } else require(end && !end->has_value());
        require(fixture.close_and_remove());
    }
    auto empty = temporary({});
    auto opened = cx::fs::open_read(empty.path()); require(opened);
    auto source = StreamingFile::take(std::move(*opened), 8, 8); require(source);
    const auto end = (*source)();
    require(end && !end->has_value() && !source->is_open() && source->transferred_bytes() == 0);
}

void current_cursor_and_typed_read_error() {
    auto fixture = temporary(bytes_of("prefix-tail"));
    auto opened = cx::fs::open_read(fixture.path()); require(opened);
    std::array<std::byte, 7> prefix{};
    require(cx::io::read_exact(*opened, cx::MutableBytes(prefix)));
    auto source = StreamingFile::take(std::move(*opened), 2, 4); require(source);
    require(collect(*source) == bytes_of("tail") && !source->is_open());

    auto writer = cx::fs::open_write(fixture.path(), cx::fs::WriteMode::append); require(writer);
    auto wrong_mode = StreamingFile::take(std::move(*writer), 2, 4); require(wrong_mode);
    const auto failed = (*wrong_mode)();
    require(!failed && failed.error().code == static_cast<int>(StreamingFileErrorCode::read));
    require(!wrong_mode->is_open() && wrong_mode->file_error());
    require(wrong_mode->file_error()->kind() == cx::fs::FileErrorCode::wrong_mode);
    require(failed.error().message.find("cx.fs.wrong_mode") != std::string::npos);
    require(fixture.close_and_remove());
    const auto closed = StreamingFile::take(cx::fs::File{}, 2, 4);
    require(!closed && closed.error().code == StreamingFileErrorCode::closed && closed.error().file_error);
}

void actual_app_test_client_and_explicit_file_ref() {
    const auto expected = bytes_of(std::string("A\0BC\nD", 6));
    auto fixture = temporary(expected);
    const auto file = cx::fs::file(fixture.path());
    App app; auto limits = options(); limits.download_name = "report-2026.bin";
    require(app.add(download_route(), [file, limits](const RequestContext&) {
        auto response = stream_file_response(file, limits); require(response);
        require(response->body.empty() && response->stream && !response->headers.first("Content-Length"));
        return std::move(*response);
    }));
    TestClient client(app);
    const auto response = client.send(TestRequest("GET", "/download")); require(response);
    require(response->response.body == expected && !response->response.stream);
    require(response->response.headers.first("Content-Type") == "application/octet-stream");
    const auto disposition = response->response.headers.first("Content-Disposition");
    require(disposition && disposition->starts_with("attachment;") &&
        disposition->find("report-2026.bin") != disposition->npos);
    const auto doc = openapi_document(app, {"Files", "1.0", {}});
    require(doc.at("paths").at("/download").at("get").at("responses").at("200")
        .at("content").as<cx::json::object>().contains("application/octet-stream"));
    require(fixture.close_and_remove());
}

void test_client_limits_and_discard_release_handles() {
    for (unsigned mode = 0; mode != 4; ++mode) {
        auto fixture = temporary(bytes_of("1234567")); App app;
        auto opts = options(2, mode == 0 ? 4 : 16);
        const auto selected = fixture.path();
        require(app.add(download_route(), [selected, opts](const RequestContext&) {
            auto response = stream_file_response(selected, opts); require(response); return std::move(*response);
        }));
        if (mode == 3) {
            cx::http::Request request; request.target = "/download";
            auto response = app.dispatch(request);
            require(response.stream); response.stream.reset(); // Never consume the file.
        } else {
            TestClientLimits limits;
            if (mode == 1) limits.max_body_bytes = 1;
            if (mode == 2) limits.max_producer_calls = 1;
            TestClient client(app, limits);
            const auto response = client.send(TestRequest("GET", "/download")); require(!response);
            require(response.error().code == (mode == 0 ? TestClientErrorCode::producer_failed :
                mode == 1 ? TestClientErrorCode::byte_limit : TestClientErrorCode::call_limit));
            if (mode == 0) require(response.error().detail.find("max_bytes") != std::string::npos);
        }
        // On platforms requiring closed handles before deletion this also
        // exercises cleanup after failure/early collection termination.
        require(fixture.close_and_remove());
    }
}

void setup_errors_are_explicit_and_do_not_echo_paths() {
    auto fixture = temporary({});
    auto missing_native = fixture.path().native();
    missing_native += ".not-created-private-name";
    const auto missing = cx::Path::native(std::move(missing_native)); require(missing);
    const auto unavailable = stream_file_response(*missing, options());
    require(!unavailable && unavailable.error().code == StreamingFileErrorCode::open && unavailable.error().file_error);
    require(unavailable.error().detail.find("private-name") == std::string::npos);
    for (unsigned mode = 0; mode != 6; ++mode) {
        auto opts = options();
        if (mode == 0) opts.content_type.clear();
        if (mode == 1) opts.content_type = "text/plain\r\ninvalid";
        if (mode == 2) opts.chunk_bytes = 0;
        if (mode == 3) opts.max_bytes = 0;
        if (mode == 4) opts.max_bytes = std::numeric_limits<std::size_t>::max();
        if (mode == 5) opts.headers.max_fields = 0;
        const auto response = stream_file_response(cx::Path{}, opts);
        require(!response);
        require(response.error().code == (mode <= 1 ? StreamingFileErrorCode::invalid_content_type :
            mode == 5 ? StreamingFileErrorCode::header : StreamingFileErrorCode::invalid_options));
    }
    for (const auto& name : std::vector<std::string>{"", "..", "../file", "bad\\file", "bad\"name", "bad\r\nname", " report.txt", std::string(256, 'x')}) {
        auto opts = options(); opts.download_name = name;
        const auto response = stream_file_response(cx::Path{}, opts);
        require(!response && response.error().code == StreamingFileErrorCode::invalid_download_name);
    }
    {
        auto opened = cx::fs::open_read(fixture.path()); require(opened);
        auto invalid = options(); invalid.content_type.clear();
        const auto response = stream_file_response(std::move(*opened), invalid);
        require(!response && !opened->is_open());
    }
    require(fixture.close_and_remove());
}
void native_file_route_ranges() {
    auto fixture=temporary(bytes_of("0123456789"));
    App app;
    cx::http::RangeFileOptions options;
    options.content_type="text/plain";
    options.read.max_bytes=16;
    require(add_file_route(app,download_route(),cx::fs::file(fixture.path()),options));
    TestClient client(app);

    const auto full=client.send(TestRequest("GET","/download"));
    require(full && full->response.status==200 && full->response.body==bytes_of("0123456789"));
    require(full->response.headers.first("Accept-Ranges")=="bytes");

    TestRequest closed("GET","/download");
    closed.header("Range","bytes=2-4");
    const auto partial=client.send(closed);
    require(partial && partial->response.status==206 && partial->response.body==bytes_of("234"));
    require(partial->response.headers.first("Content-Range")=="bytes 2-4/10");
    require(partial->response.headers.first("Content-Length")=="3");

    TestRequest suffix("GET","/download");
    suffix.header("Range","bytes=-2");
    auto end=client.send(suffix);
    require(end && end->response.status==206 && end->response.body==bytes_of("89"));

    TestRequest absent("GET","/download");
    absent.header("Range","bytes=20-30");
    auto unsatisfied=client.send(absent);
    require(unsatisfied && unsatisfied->response.status==416 && unsatisfied->response.body.empty());
    require(unsatisfied->response.headers.first("Content-Range")=="bytes */10");

    TestRequest malformed("GET","/download");
    malformed.header("Range","bytes=bad");
    auto bad=client.send(malformed);
    require(bad && bad->response.status==400);

    TestRequest conditional("GET","/download");
    conditional.header("Range","bytes=0-1").header("If-Range","\"caller-tag\"");
    auto unvalidated=client.send(conditional);
    require(unvalidated && unvalidated->response.status==200 && unvalidated->response.body==bytes_of("0123456789"));

    const auto doc=openapi_document(app,{"Ranged download","1.0",{}});
    const auto& responses=doc.at("paths").at("/download").at("get").at("responses");
    require(responses.at("206").at("content").as<cx::json::object>().contains("text/plain"));
    require(responses.at("206").at("headers").as<cx::json::object>().contains("Content-Range"));
    require(responses.at("416").at("headers").as<cx::json::object>().contains("Accept-Ranges"));
    require(responses.as<cx::json::object>().contains("416"));
    require(fixture.close_and_remove());
}
} // namespace

int main() {
    owned_reader_chunk_boundaries_and_eof_close();
    exact_limit_probe_and_oversized_error();
    current_cursor_and_typed_read_error();
    actual_app_test_client_and_explicit_file_ref();
    test_client_limits_and_discard_release_handles();
    setup_errors_are_explicit_and_do_not_echo_paths();
    native_file_route_ranges();
}
