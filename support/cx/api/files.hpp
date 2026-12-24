// SPDX-License-Identifier: Apache-2.0
#pragma once
// Optional CX API + CoreFS surface; deliberately separate from cx/api.hpp.
#include <cx/api/app.hpp>
#include <cx/api/errors.hpp>
#include <cx/fs/file.hpp>
#include <cx/fs/ref.hpp>
#include <cx/http/exchange.hpp>
#include <cx/http/media.hpp>
#include <cx/http/range_file.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <expected>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::api {
enum class StreamingFileErrorCode {
    invalid_options = 1,
    invalid_content_type = 2,
    invalid_download_name = 3,
    open = 4,
    closed = 5,
    header = 6,
    // ProducerError::code values for errors after response construction.
    read = 2001,
    close = 2002,
    byte_limit = 2003,
    no_progress = 2004,
    invalid_count = 2005
};
struct StreamingFileError {
    StreamingFileErrorCode code;
    std::string detail;
    std::optional<cx::fs::FileError> file_error;
    std::optional<cx::http::HeaderError> header_error;
    std::optional<cx::http::MediaError> media_error;
};
struct StreamingFileOptions {
    // Must be explicitly supplied. No extension/path inference is performed.
    std::string content_type;
    std::size_t chunk_bytes = 64u * 1024u;
    std::size_t max_bytes = 16u * 1024u * 1024u;
    std::optional<std::string> download_name;
    cx::http::HeaderOptions headers{};
};

// Owned binary reader from the File's current cursor. No size, identity,
// timestamp, path reopening or whole-file content read is needed.
class StreamingFile {
    cx::fs::File file_;
    std::size_t chunk_bytes_, max_bytes_, transferred_ = 0;
    bool eof_seen_ = false, finished_ = false;
    std::optional<cx::http::ProducerError> failure_;
    std::optional<cx::fs::FileError> file_error_, secondary_close_error_;
    StreamingFile(cx::fs::File file, std::size_t chunk_bytes, std::size_t max_bytes)
        : file_(std::move(file)), chunk_bytes_(chunk_bytes), max_bytes_(max_bytes) {}

    cx::http::ChunkResult fail(StreamingFileErrorCode code, std::string detail,
        std::optional<cx::fs::FileError> cause = {}) {
        file_error_ = cause;
        if (file_.is_open()) {
            const auto closed = file_.close();
            if (!closed) {
                secondary_close_error_ = closed.error();
                detail += "; close: " + std::string(closed.error().code());
            }
        }
        failure_ = cx::http::ProducerError{std::move(detail), static_cast<int>(code)};
        return std::unexpected(*failure_);
    }
    cx::http::ChunkResult finish() {
        if (file_.is_open()) {
            const auto closed = file_.close();
            if (!closed) return fail(StreamingFileErrorCode::close,
                std::string(closed.error().code()), closed.error());
        }
        finished_ = true;
        return std::optional<std::vector<std::byte>>{};
    }
public:
    StreamingFile(const StreamingFile&) = delete;
    StreamingFile& operator=(const StreamingFile&) = delete;
    StreamingFile(StreamingFile&&) noexcept = default;
    StreamingFile& operator=(StreamingFile&&) noexcept = default;
    ~StreamingFile() = default;

    [[nodiscard]] static std::expected<StreamingFile, StreamingFileError> take(
        cx::fs::File file, std::size_t chunk_bytes, std::size_t max_bytes) {
        if (chunk_bytes == 0 || max_bytes == 0 || max_bytes > std::numeric_limits<std::size_t>::max() - 2)
            return std::unexpected(StreamingFileError{StreamingFileErrorCode::invalid_options,
                "Streaming file requires positive byte bounds and a representable EOF budget", {}, {}, {}});
        if (!file.is_open()) return std::unexpected(StreamingFileError{StreamingFileErrorCode::closed,
            "Streaming file requires an open owned File",
            cx::fs::FileError{cx::fs::FileErrorCode::closed, cx::fs::FileOperation::read_some}, {}, {}});
        return StreamingFile(std::move(file), chunk_bytes, max_bytes);
    }
    [[nodiscard]] bool is_open() const noexcept { return file_.is_open(); }
    [[nodiscard]] std::size_t transferred_bytes() const noexcept { return transferred_; }
    [[nodiscard]] std::optional<cx::fs::FileError> file_error() const noexcept { return file_error_; }
    [[nodiscard]] std::optional<cx::fs::FileError> secondary_close_error() const noexcept { return secondary_close_error_; }

    [[nodiscard]] cx::http::ChunkResult operator()() {
        if (failure_) return std::unexpected(*failure_);
        if (finished_) return std::optional<std::vector<std::byte>>{};
        if (eof_seen_) return finish();
        if (transferred_ == max_bytes_) {
            // Distinguish exact EOF from an oversized source. The probe byte is
            // never sent, so exceeding the cap cannot become a truncated success.
            std::array<std::byte, 1> probe{};
            const auto read = file_.read_some(cx::MutableBytes(probe));
            if (!read) return fail(StreamingFileErrorCode::read,
                std::string(read.error().code()), read.error());
            if (read->count > probe.size()) return fail(StreamingFileErrorCode::invalid_count,
                "Streaming file reader returned an invalid probe count");
            if (read->count != 0) return fail(StreamingFileErrorCode::byte_limit,
                "Streaming file exceeds max_bytes");
            if (read->eof) return finish();
            return fail(StreamingFileErrorCode::no_progress,
                "Streaming file reader made no progress before EOF");
        }
        std::vector<std::byte> bytes(std::min(chunk_bytes_, max_bytes_ - transferred_));
        const auto read = file_.read_some(cx::MutableBytes(bytes.data(), bytes.size()));
        if (!read) return fail(StreamingFileErrorCode::read,
            std::string(read.error().code()), read.error());
        if (read->count > bytes.size()) return fail(StreamingFileErrorCode::invalid_count,
            "Streaming file reader returned an invalid byte count");
        if (read->count == 0) {
            if (read->eof) return finish();
            return fail(StreamingFileErrorCode::no_progress,
                "Streaming file reader made no progress before EOF");
        }
        bytes.resize(read->count);
        transferred_ += read->count;
        eof_seen_ = read->eof;
        // CoreFS can return a confirmed prefix and latch a read error. Leave
        // the next read to report it rather than turning that prefix into EOF.
        return std::optional<std::vector<std::byte>>(std::move(bytes));
    }
};

namespace streaming_file_detail {
inline bool download_name_allowed(std::string_view name) {
    if (name.empty() || name.size() > 255 || name == "." || name == ".." ||
        name.front() == ' ' || name.back() == ' ') return false;
    for (const unsigned char ch : name) {
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
            ch == ' ' || ch == '_' || ch == '-' || ch == '.') continue;
        return false;
    }
    return true;
}
inline std::expected<cx::http::Response, StreamingFileError> metadata(const StreamingFileOptions& options) {
    if (options.chunk_bytes == 0 || options.max_bytes == 0 ||
        options.max_bytes > std::numeric_limits<std::size_t>::max() - 2)
        return std::unexpected(StreamingFileError{StreamingFileErrorCode::invalid_options,
            "Streaming file requires positive byte bounds and a representable EOF budget", {}, {}, {}});
    const auto media = cx::http::MediaType::parse(options.content_type);
    if (!media) return std::unexpected(StreamingFileError{StreamingFileErrorCode::invalid_content_type,
        "Streaming file requires an explicit valid Content-Type", {}, {}, media.error()});
    const auto type = media->serialize();
    if (!type) return std::unexpected(StreamingFileError{StreamingFileErrorCode::invalid_content_type,
        "Could not format streaming file Content-Type", {}, {}, type.error()});
    cx::http::Response response;
    response.headers = cx::http::Headers(options.headers);
    if (const auto set = response.headers.set("Content-Type", *type); !set)
        return std::unexpected(StreamingFileError{StreamingFileErrorCode::header,
            "Could not set streaming file Content-Type", {}, set.error(), {}});
    if (options.download_name) {
        if (!download_name_allowed(*options.download_name))
            return std::unexpected(StreamingFileError{StreamingFileErrorCode::invalid_download_name,
                "Download name must be a simple ASCII basename using letters, digits, spaces, dot, underscore or hyphen", {}, {}, {}});
        const cx::http::DispositionParameter name{"filename", *options.download_name, {}, false};
        const auto disposition = cx::http::ContentDisposition::make("attachment",
            std::span<const cx::http::DispositionParameter>(&name, 1));
        if (!disposition) return std::unexpected(StreamingFileError{StreamingFileErrorCode::invalid_download_name,
            "Could not format download disposition", {}, {}, disposition.error()});
        const auto formatted = disposition->serialize();
        if (!formatted) return std::unexpected(StreamingFileError{StreamingFileErrorCode::invalid_download_name,
            "Could not serialize download disposition", {}, {}, formatted.error()});
        if (const auto set = response.headers.set("Content-Disposition", *formatted); !set)
            return std::unexpected(StreamingFileError{StreamingFileErrorCode::header,
                "Could not set download disposition", {}, set.error(), {}});
    }
    return response;
}
inline std::expected<cx::http::Response, StreamingFileError> attach(
    cx::http::Response response, cx::fs::File file, const StreamingFileOptions& options) {
    auto source = StreamingFile::take(std::move(file), options.chunk_bytes, options.max_bytes);
    if (!source) return std::unexpected(std::move(source.error()));
    response.stream = cx::http::ResponseStream::own(std::move(*source));
    response.stream->max_producer_calls = options.max_bytes + 2;
    response.stream->chunk.max_chunk_bytes = std::min(options.chunk_bytes, options.max_bytes);
    response.stream->chunk.max_payload_bytes = options.max_bytes;
    response.stream->chunk.max_chunks = options.max_bytes;
    return response;
}
} // namespace streaming_file_detail

[[nodiscard]] inline std::expected<cx::http::Response, StreamingFileError> stream_file_response(
    cx::fs::File file, StreamingFileOptions options) {
    auto response = streaming_file_detail::metadata(options);
    if (!response) return std::unexpected(std::move(response.error()));
    return streaming_file_detail::attach(std::move(*response), std::move(file), options);
}
[[nodiscard]] inline std::expected<cx::http::Response, StreamingFileError> stream_file_response(
    const cx::Path& path, StreamingFileOptions options) {
    auto response = streaming_file_detail::metadata(options);
    if (!response) return std::unexpected(std::move(response.error()));
    auto file = cx::fs::open_read(path);
    if (!file) return std::unexpected(StreamingFileError{StreamingFileErrorCode::open,
        "Could not open the selected streaming file", file.error(), {}, {}});
    return streaming_file_detail::attach(std::move(*response), std::move(*file), options);
}
[[nodiscard]] inline std::expected<cx::http::Response, StreamingFileError> stream_file_response(
    const cx::fs::FileRef& file, StreamingFileOptions options) {
    return stream_file_response(file.path(), std::move(options));
}
[[nodiscard]] inline ResponseSpec stream_file_response_spec(
    std::string content_type, std::string description = "File download") {
    return {200, std::move(description),
        BodySpec{std::move(content_type), cx::json::object{{"type", "string"}, {"format", "binary"}}, true}};
}

namespace file_route_detail {
inline cx::http::Response failure(const cx::http::RangeFileError& error) {
    cx::http::Problem problem;
    if(std::holds_alternative<cx::http::RangeParseError>(error) ||
       std::holds_alternative<cx::http::RangeFilePolicyError>(error)) {
        problem.status=400;
        problem.title="Bad Request";
        problem.detail="Invalid or unsupported byte range";
    } else if(const auto* content=std::get_if<cx::fs::ContentError>(&error);
              content && content->kind()==cx::fs::ContentErrorCode::open_failed) {
        problem.status=404;
        problem.title="Not Found";
        problem.detail="The selected file is unavailable";
    } else return internal_error_response();
    return http_error_response(HttpError(std::move(problem)));
}

inline void declare_response(RouteSpec& route,ResponseSpec response) {
    auto existing=std::find_if(route.responses.begin(),route.responses.end(),
        [&](const auto& item) { return item.status==response.status; });
    if(existing==route.responses.end()) route.responses.push_back(std::move(response));
    else {
        existing->body=std::move(response.body);
        for(auto& header:response.headers)
            if(std::none_of(existing->headers.begin(),existing->headers.end(),[&](const auto& candidate) {
                return cx::http::detail::ascii_iequals(candidate.name,header.name);
            })) existing->headers.push_back(std::move(header));
    }
}
} // namespace file_route_detail

// Registers a bounded ordinary GET for an explicitly selected FileRef.
// Range selection never changes the chosen file. A valid single byte range
// receives 206; an unsatisfiable range receives 416. If-Range opts out of
// partial transfer because this helper does not issue representation validators.
template<class Application>
std::expected<void,AppError> add_file_route(Application& app,RouteSpec route,
    cx::fs::FileRef file,cx::http::RangeFileOptions options={}) {
    auto media=cx::http::MediaType::parse(options.content_type);
    if(route.method!="GET" || !media || media->type()=="*" || media->subtype()=="*" ||
       options.range.max_ranges==0 || options.range.max_header_bytes==0)
        return std::unexpected(AppError{AppErrorCode::invalid_metadata,
            "File route requires GET, explicit content type and positive range limits",{}});
    auto formatted=media->serialize();
    if(!formatted)
        return std::unexpected(AppError{AppErrorCode::invalid_metadata,"Invalid file media type",{}});
    options.content_type=std::move(*formatted);
    options.advertise_accept_ranges=true;
    auto binary=stream_file_response_spec(media->essence(),"File contents");
    binary.headers={
        {"Accept-Ranges",true,cx::json::object{{"type","string"},{"const","bytes"}},"Supported range unit"},
        {"Content-Length",true,cx::json::object{{"type","integer"},{"minimum",0}},"Response body bytes"}};
    file_route_detail::declare_response(route,binary);
    binary.status=206;
    binary.description="Partial Content";
    binary.headers.push_back({"Content-Range",true,cx::json::object{{"type","string"}},"Selected range and complete length"});
    ResponseSpec unsatisfied{416,"Range Not Satisfiable",{}};
    unsatisfied.headers=binary.headers;
    file_route_detail::declare_response(route,std::move(binary));
    file_route_detail::declare_response(route,std::move(unsatisfied));
    for(const auto& [status,description]:{std::pair{400u,"Bad Request"},
                                        std::pair{404u,"Not Found"},
                                        std::pair{500u,"Internal Server Error"}})
        file_route_detail::declare_response(route,{status,description,
            BodySpec{"application/problem+json",http_problem_schema(),true}});

    return app.add(std::move(route),[file=std::move(file),options=std::move(options)]
        (const RequestContext& context) {
            const auto& headers=context.request().headers;
            auto response=headers.first("If-Range")
                ? cx::http::range_file_response(file,options)
                : cx::http::range_file_response(file,headers,options);
            if(!response) return file_route_detail::failure(response.error());
            return std::move(*response);
        });
}
} // namespace cx::api
