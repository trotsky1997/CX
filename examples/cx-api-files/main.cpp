// SPDX-License-Identifier: Apache-2.0
#include <cx/api.hpp>
#include <cx/api_files.hpp>
#include <cx/http/problem.hpp>

#include <iostream>
#include <string_view>
#include <utility>
#include <vector>

namespace {
cx::http::Response problem(unsigned status, std::string title) {
    cx::http::Problem value; value.status = status; value.title = std::move(title);
    auto response = cx::http::build_problem_response(value);
    if (response) return std::move(*response);
    cx::http::Response fallback; fallback.status = 500; fallback.reason = "Internal Server Error";
    return fallback;
}
}
int main(int argc, char** argv) {
    if (argc < 2 || std::string_view(argv[1]) == "--help") {
        std::cerr << "Usage: cx-api-files-example <explicit-local-file-utf8> [runner options]\n";
        return argc < 2 ? 2 : 0;
    }
    const auto selected = cx::Path::from_utf8(std::string_view(argv[1]));
    if (!selected) { std::cerr << "Local file argument must be a valid UTF-8 path\n"; return 2; }
    cx::api::App app;
    cx::api::StreamingFileOptions file_options;
    file_options.content_type = "application/octet-stream";
    file_options.download_name = "download.bin";
    file_options.chunk_bytes = 64 * 1024;
    file_options.max_bytes = 8 * 1024 * 1024;
    cx::api::RouteSpec download;
    download.path = "/download"; download.operation_id = "downloadSelectedFile";
    download.summary = "Stream the one file explicitly selected when starting this application";
    download.responses = {
        cx::api::stream_file_response_spec(file_options.content_type),
        {404, "Selected file could not be opened", {}}};
    const auto registered = app.add(std::move(download),
        [path = *selected, file_options](const cx::api::RequestContext&) {
            auto response = cx::api::stream_file_response(path, file_options);
            if (response) return std::move(*response);
            if (response.error().code == cx::api::StreamingFileErrorCode::open)
                return problem(404, "Selected file unavailable");
            return problem(500, "File response configuration failed");
        });
    if (!registered) { std::cerr << registered.error().detail << '\n'; return 2; }
    const cx::api::OpenApiInfo info{"CX selected file", "1.0", "Owned bounded streaming of one caller-selected file"};
    if (!cx::api::expose_openapi(app, info) || !cx::api::mount_docs(app, info, true)) return 2;
    std::vector<std::string_view> arguments;
    for (int i = 2; i < argc; ++i) arguments.emplace_back(argv[i]);
    const auto request = cx::api::parse_runner_arguments(arguments);
    if (!request) { std::cerr << request.error().detail << '\n'; return 2; }
    auto result = cx::api::run(app, *request, {}, {}, info);
    if (!result) { std::cerr << result.error().detail << '\n'; return 1; }
    if (request->emit_openapi) std::cout << *result << '\n';
    return 0;
}
