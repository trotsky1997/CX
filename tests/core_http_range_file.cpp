// SPDX-License-Identifier: Apache-2.0
#include <cx/http/range_file.hpp>

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <variant>
#include <vector>

namespace {

using cx::http::RangeFileError;
using cx::http::RangeFileOptions;
using cx::http::RangeFilePolicyError;
using cx::http::MultiRangePolicy;
using cx::http::Response;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

std::string body_text(const Response& response) {
    std::string result;
    result.reserve(response.body.size());
    for (const std::byte byte : response.body) {
        result.push_back(static_cast<char>(std::to_integer<unsigned char>(byte)));
    }
    return result;
}

std::optional<std::string> header(const Response& response, std::string_view name) {
    const auto value = response.headers.first(name);
    if (!value) return std::nullopt;
    return std::string(*value);
}

struct TempFixture {
    std::filesystem::path directory;
    std::filesystem::path path;

    TempFixture() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        directory = std::filesystem::temp_directory_path() /
                    ("cx-http-range-file-" + std::to_string(stamp));
        std::filesystem::create_directories(directory);
        path = directory / "payload.bin";
        std::ofstream out(path, std::ios::binary);
        out.write("0123456789", 10);
        if (!out) throw std::runtime_error("could not create range test fixture");
    }

    ~TempFixture() {
        std::error_code ignored;
        std::filesystem::remove_all(directory, ignored);
    }

    cx::fs::FileRef file_ref() const {
        auto path_result = cx::Path::native(path);
        if (!path_result) throw std::runtime_error("temporary path was rejected");
        return cx::fs::file(std::move(*path_result));
    }
};

void check_successful_responses(const cx::fs::FileRef& file) {
    auto full = cx::http::range_file_response(file);
    check(static_cast<bool>(full), "no Range header yields a full response");
    if (full) {
        check(full->status == 200 && full->reason == "OK", "full response status and reason");
        check(body_text(*full) == "0123456789", "full response contains all file bytes");
        check(header(*full, "Content-Length") == std::optional<std::string>{"10"},
              "full response Content-Length matches its body");
        check(header(*full, "Content-Type") ==
                  std::optional<std::string>{"application/octet-stream"},
              "full response carries the default content type");
    }

    auto partial = cx::http::range_file_response(
        file, std::optional<std::string_view>{"bytes=2-5"});
    check(static_cast<bool>(partial), "satisfiable closed range succeeds");
    if (partial) {
        check(partial->status == 206 && partial->reason == "Partial Content",
              "partial response status and reason");
        check(body_text(*partial) == "2345", "closed range returns the requested bytes");
        check(header(*partial, "Content-Range") == std::optional<std::string>{"bytes 2-5/10"},
              "closed range Content-Range is correct");
        check(header(*partial, "Content-Length") == std::optional<std::string>{"4"},
              "partial Content-Length matches its body");
    }

    auto open_ended = cx::http::range_file_response(
        file, std::optional<std::string_view>{"bytes=7-"});
    check(static_cast<bool>(open_ended), "open-ended range succeeds");
    if (open_ended) {
        check(body_text(*open_ended) == "789", "open-ended range reaches the file end");
        check(header(*open_ended, "Content-Range") ==
                  std::optional<std::string>{"bytes 7-9/10"},
              "open-ended range Content-Range is correct");
    }

    auto suffix = cx::http::range_file_response(
        file, std::optional<std::string_view>{"bytes=-3"});
    check(static_cast<bool>(suffix), "suffix range succeeds");
    if (suffix) {
        check(body_text(*suffix) == "789", "suffix range returns the final bytes");
        check(header(*suffix, "Content-Range") == std::optional<std::string>{"bytes 7-9/10"},
              "suffix range Content-Range is correct");
    }

    RangeFileOptions advertised;
    advertised.advertise_accept_ranges = true;
    auto with_accept_ranges = cx::http::range_file_response(file, advertised);
    check(static_cast<bool>(with_accept_ranges), "advertise_accept_ranges full response succeeds");
    if (with_accept_ranges) {
        check(header(*with_accept_ranges, "Accept-Ranges") == std::optional<std::string>{"bytes"},
              "full response advertises byte ranges when requested");
    }
}

void check_empty_and_unsatisfiable(const TempFixture& fixture) {
    const auto empty_path = fixture.directory / "empty.bin";
    { std::ofstream out(empty_path, std::ios::binary); }
    auto checked_path = cx::Path::native(empty_path);
    check(static_cast<bool>(checked_path), "empty fixture path is accepted");
    if (!checked_path) return;
    auto empty_file = cx::fs::file(std::move(*checked_path));
    auto empty_full = cx::http::range_file_response(empty_file);
    check(static_cast<bool>(empty_full), "empty file full response succeeds");
    if (empty_full) {
        check(empty_full->status == 200 && empty_full->body.empty(),
              "empty file full response has an empty body");
        check(header(*empty_full, "Content-Length") == std::optional<std::string>{"0"},
              "empty file Content-Length is zero");
    }
    auto empty_range = cx::http::range_file_response(
        empty_file, std::optional<std::string_view>{"bytes=0-0"});
    check(static_cast<bool>(empty_range), "empty file range produces an unsatisfiable response");
    if (empty_range) {
        check(empty_range->status == 416 && empty_range->reason == "Range Not Satisfiable",
              "empty file unsatisfiable status and reason");
        check(empty_range->body.empty(), "416 response body is empty");
        check(header(*empty_range, "Content-Range") == std::optional<std::string>{"bytes */0"},
              "empty file 416 Content-Range is bytes */0");
        check(header(*empty_range, "Content-Length") == std::optional<std::string>{"0"},
              "empty file 416 Content-Length is zero");
    }

    auto file = fixture.file_ref();
    auto beyond_end = cx::http::range_file_response(
        file, std::optional<std::string_view>{"bytes=10-12"});
    check(static_cast<bool>(beyond_end), "out-of-bounds range produces a 416 response");
    if (beyond_end) {
        check(beyond_end->status == 416 && beyond_end->body.empty(),
              "out-of-bounds range is unsatisfiable with no body");
        check(header(*beyond_end, "Content-Range") == std::optional<std::string>{"bytes */10"},
              "out-of-bounds range reports representation length");
    }
}

void check_errors(const TempFixture& fixture) {
    auto file = fixture.file_ref();
    auto malformed = cx::http::range_file_response(
        file, std::optional<std::string_view>{"bytes=not-a-range"});
    check(!malformed && std::holds_alternative<cx::http::RangeParseError>(malformed.error()),
          "malformed Range is preserved as a RangeParseError");

    auto multiple = cx::http::range_file_response(
        file, std::optional<std::string_view>{"bytes=0-1,4-5"});
    check(!multiple && std::holds_alternative<RangeFilePolicyError>(multiple.error()),
          "multiple ranges are rejected by default");
    if (!multiple && std::holds_alternative<RangeFilePolicyError>(multiple.error())) {
        check(std::get<RangeFilePolicyError>(multiple.error()) ==
                  RangeFilePolicyError::multiple_ranges_unsupported,
              "multiple-range error identifies unsupported range specs");
    }

    RangeFileOptions ignore_multiple;
    ignore_multiple.multiple_ranges = MultiRangePolicy::ignore_to_full_response;
    auto ignored = cx::http::range_file_response(
        file, std::optional<std::string_view>{"bytes=0-1,4-5"}, ignore_multiple);
    check(static_cast<bool>(ignored), "ignore-to-full policy accepts multiple range specs");
    if (ignored) {
        check(ignored->status == 200 && body_text(*ignored) == "0123456789",
              "ignore-to-full policy returns the complete representation");
    }

    cx::http::Headers request_headers;
    check(static_cast<bool>(request_headers.append("Range", "bytes=0-1")),
          "first Range request header is accepted");
    check(static_cast<bool>(request_headers.append("Range", "bytes=4-5")),
          "second Range request header is accepted");
    auto duplicate_headers = cx::http::range_file_response(file, request_headers);
    check(!duplicate_headers &&
              std::holds_alternative<RangeFilePolicyError>(duplicate_headers.error()),
          "duplicate Range header fields are rejected by default");
    if (!duplicate_headers &&
        std::holds_alternative<RangeFilePolicyError>(duplicate_headers.error())) {
        check(std::get<RangeFilePolicyError>(duplicate_headers.error()) ==
                  RangeFilePolicyError::multiple_range_headers_unsupported,
              "duplicate-header error identifies multiple Range fields");
    }

    RangeFileOptions short_read;
    short_read.read.max_bytes = 4;
    auto too_large = cx::http::range_file_response(file, short_read);
    check(!too_large && std::holds_alternative<cx::fs::ContentError>(too_large.error()),
          "bounded read failure remains a filesystem ContentError");
    if (!too_large && std::holds_alternative<cx::fs::ContentError>(too_large.error())) {
        check(std::get<cx::fs::ContentError>(too_large.error()).kind() ==
                  cx::fs::ContentErrorCode::read_failed,
              "bounded read failure reports a read error");
    }

    const auto missing_path = fixture.directory / "missing.bin";
    auto checked_missing = cx::Path::native(missing_path);
    check(static_cast<bool>(checked_missing), "missing fixture path is accepted");
    if (!checked_missing) return;
    auto missing_file = cx::fs::file(std::move(*checked_missing));
    auto missing = cx::http::range_file_response(missing_file);
    check(!missing && std::holds_alternative<cx::fs::ContentError>(missing.error()),
          "missing file open failure is preserved as ContentError");
    if (!missing && std::holds_alternative<cx::fs::ContentError>(missing.error())) {
        check(std::get<cx::fs::ContentError>(missing.error()).kind() ==
                  cx::fs::ContentErrorCode::open_failed,
              "missing file reports an open failure");
    }
}

} // namespace

int main() {
    try {
        TempFixture fixture;
        const auto file = fixture.file_ref();
        check_successful_responses(file);
        check_empty_and_unsatisfiable(fixture);
        check_errors(fixture);
    } catch (const std::exception& error) {
        std::cerr << "fixture/test setup failed: " << error.what() << '\n';
        return 2;
    }
    return failures == 0 ? 0 : 1;
}
