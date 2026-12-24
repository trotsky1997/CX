// SPDX-License-Identifier: Apache-2.0
#include <cx/api.hpp>
#include <cx/api/multipart.hpp>
#include <cx/http/model.hpp>

#include <cstddef>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

struct UploadSummary {
    std::string title;
    std::vector<std::string> tags;
    std::string filename;
    std::size_t bytes = 0;
    std::string content_type;
    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&UploadSummary::title>("title"),
            cx::model::field<&UploadSummary::tags>("tags"),
            cx::model::field<&UploadSummary::filename>("filename"),
            cx::model::field<&UploadSummary::bytes>("bytes"),
            cx::model::field<&UploadSummary::content_type>("content_type"));
    }
};
int main(int argc, char** argv) {
    using namespace cx::api;
    App app; MultipartInputOptions options;
    options.parse.max_total_bytes = 2 * 1024 * 1024;
    options.parse.max_file_bytes = 1024 * 1024;
    options.parse.max_files = 1;
    options.parse.max_field_bytes = 1024;
    options.parse.allow_empty_filename = false;
    auto tags = multipart_text("tag", false, true, "Optional repeated tags"); tags.max_count = 8;
    RouteSpec upload;
    upload.method = "POST"; upload.path = "/upload"; upload.operation_id = "inspectUpload";
    upload.summary = "Inspect bounded text fields and an owned upload without storing it";
    upload.responses.push_back({201, "Upload metadata",
        BodySpec{"application/json", cx::model::schema<UploadSummary>(), true}});
    auto added = add_multipart(app, std::move(upload),
        {multipart_text("title", true, false, "Upload title"), std::move(tags),
            multipart_file("attachment", true, false, "One in-memory file")},
        [](const RequestContext&, MultipartInput input) {
            auto title = input.text("title"); if (!title) return multipart_error_response(title.error());
            auto tags = input.texts("tag"); if (!tags) return multipart_error_response(tags.error());
            auto file = input.file("attachment"); if (!file) return multipart_error_response(file.error());
            std::string type;
            if (file->content_type) {
                const auto formatted = file->content_type->serialize();
                if (formatted) type = *formatted;
            }
            UploadSummary summary{std::move(*title), std::move(*tags),
                file->filename.value_or(""), file->bytes.size(), std::move(type)};
            auto response = cx::http::json_response(summary, 201);
            if (response) return std::move(*response);
            cx::http::Response failure; failure.status = 500; failure.reason = "Internal Server Error"; return failure;
        }, options);
    if (!added) { std::cerr << added.error().detail << '\n'; return 2; }
    RouteSpec page; page.path = "/"; page.operation_id = "uploadPage";
    page.responses.push_back({200, "Local upload form", BodySpec{"text/html", cx::json::object{{"type", "string"}}, true}});
    if (!app.add(std::move(page), [](const RequestContext&) {
        cx::http::Response response;
        (void)response.headers.set("Content-Type", "text/html; charset=utf-8");
        constexpr std::string_view html = R"HTML(<!doctype html>
<meta charset="utf-8"><title>CX bounded multipart upload</title>
<h1>Inspect an in-memory upload</h1>
<p>One file up to 1 MiB. This example reports metadata and does not store the upload.</p>
<form action="/upload" method="post" enctype="multipart/form-data">
<p><label>Title <input name="title" required></label></p>
<p><label>Tag <input name="tag"></label> <label>Another tag <input name="tag"></label></p>
<p><label>File <input name="attachment" type="file" required></label></p>
<button>Inspect upload</button>
</form>)HTML";
        for (const unsigned char ch : html) response.body.push_back(static_cast<std::byte>(ch));
        return response;
    })) return 2;
    const OpenApiInfo info{"CX bounded upload", "1.0", "Owned multipart form fields and upload metadata"};
    if (!expose_openapi(app, info) || !mount_docs(app, info, true)) return 2;
    std::vector<std::string_view> arguments;
    for (int i = 1; i < argc; ++i) arguments.emplace_back(argv[i]);
    const auto request = parse_runner_arguments(arguments);
    if (!request) { std::cerr << request.error().detail << '\n'; return 2; }
    auto result = run(app, *request, {}, {}, info);
    if (!result) { std::cerr << result.error().detail << '\n'; return 1; }
    if (request->emit_openapi) std::cout << *result << '\n';
    return 0;
}
