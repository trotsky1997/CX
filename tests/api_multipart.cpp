// SPDX-License-Identifier: Apache-2.0
#include <cx/api/multipart.hpp>
#include <cx/api/test_client.hpp>
#include <cx/api/openapi.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace cx::api;
template<class T> void require(const T& value) { if (!static_cast<bool>(value)) std::abort(); }
std::vector<std::byte> bytes(std::string_view text) {
    std::vector<std::byte> out;
    for (const unsigned char ch : text) out.push_back(static_cast<std::byte>(ch));
    return out;
}
struct RawPart {
    std::string name;
    std::vector<std::byte> body;
    std::optional<std::string> filename, content_type;
    std::string extra_disposition;
};
constexpr std::string_view content_type = "multipart/form-data; boundary=cx-api-unit";
std::vector<std::byte> wire(const std::vector<RawPart>& parts) {
    std::vector<std::byte> out;
    const auto append = [&](std::string_view text) {
        const auto value = bytes(text); out.insert(out.end(), value.begin(), value.end());
    };
    for (const auto& part : parts) {
        append("--cx-api-unit\r\nContent-Disposition: form-data; name=\"" + part.name + "\"");
        if (part.filename) append("; filename=\"" + *part.filename + "\"");
        append(part.extra_disposition);
        append("\r\n");
        if (part.content_type) append("Content-Type: " + *part.content_type + "\r\n");
        append("\r\n"); out.insert(out.end(), part.body.begin(), part.body.end()); append("\r\n");
    }
    append("--cx-api-unit--\r\n");
    return out;
}
std::vector<RawPart> parts() {
    return {{"title", bytes("hello+%2F"), {}, "text/plain; charset=utf-8", {}},
        {"tag", bytes("one"), {}, {}, {}}, {"tag", bytes("two"), {}, {}, {}},
        {"upload", {std::byte{'A'}, std::byte{0}, std::byte{'B'}, std::byte{0xff}},
            "../../raw.bin", "application/octet-stream", {}}};
}
std::vector<MultipartFieldSpec> fields() {
    return {multipart_text("title"), multipart_text("tag", false, true), multipart_file("upload")};
}
RouteSpec route(std::string operation = "upload") {
    RouteSpec spec; spec.method = "POST"; spec.path = "/upload"; spec.operation_id = std::move(operation);
    spec.responses.push_back({201, "Uploaded", {}});
    return spec;
}
cx::http::Response response(std::string_view body) {
    cx::http::Response out; out.status = 201; out.reason = "Created"; out.body = bytes(body); return out;
}
std::string body_text(const cx::http::Response& response) {
    std::string out;
    for (const auto byte : response.body) out.push_back(static_cast<char>(std::to_integer<unsigned char>(byte)));
    return out;
}
TestRequest request(std::vector<std::byte> body, std::optional<std::string> type = std::string(content_type)) {
    TestRequest out("POST", "/upload");
    if (type) out.header("Content-Type", *type);
    out.bytes(std::move(body)); return out;
}
const cx::json::value& dereference(const cx::json::value& document, const cx::json::value& schema) {
    const auto& ref = schema.at("$ref").as<std::string>();
    constexpr std::string_view prefix = "#/components/schemas/"; require(ref.starts_with(prefix));
    return document.at("components").at("schemas").at(ref.substr(prefix.size()));
}

void actual_app_owned_text_files_and_schema() {
    App app; unsigned calls = 0; std::optional<UploadedFile> saved;
    require(add_multipart(app, route(), fields(), [&](const RequestContext& context, MultipartInput input) {
        ++calls; require(context.request().method == "POST");
        require(input.text("title").value() == "hello+%2F");
        require(input.texts("tag").value() == std::vector<std::string>{"one", "two"});
        const auto duplicate = input.field<std::string>("tag");
        require(!duplicate && duplicate.error().code == "duplicate");
        require(!input.field<std::optional<int>>("missing").value());
        saved = input.file("upload").value();
        require(saved->field_name == "upload" && saved->filename == "../../raw.bin");
        require(saved->content_type && saved->content_type->is("application", "octet-stream"));
        require(saved->part_index == 3);
        return response("accepted");
    }));
    TestClient client(app);
    auto source = wire(parts()); const auto result = client.send(request(source)); require(result);
    source.clear();
    require(result->response.status == 201 && body_text(result->response) == "accepted" && calls == 1);
    require(saved && saved->bytes == std::vector<std::byte>{std::byte{'A'}, std::byte{0}, std::byte{'B'}, std::byte{0xff}});
    require(saved->filename == "../../raw.bin"); // Pure metadata, no path or storage operation.
    const auto doc = openapi_document(app, {"Multipart", "1.0", {}});
    const auto& operation = doc.at("paths").at("/upload").at("post");
    const auto& body = operation.at("requestBody");
    require(body.at("required").as<bool>());
    const auto& schema = dereference(doc, body.at("content").at("multipart/form-data").at("schema"));
    require(schema.at("properties").at("upload").at("format").as<std::string>() == "binary");
    require(schema.at("properties").at("tag").at("type").as<std::string>() == "array");
    require(schema.at("properties").at("tag").at("items").at("type").as<std::string>() == "string");
    require(schema.at("properties").at("title").at("type").as<std::string>() == "string");
    require(!schema.at("additionalProperties").as<bool>());
    require(schema.at("required").as<cx::json::array>().size() == 2);
    for (const auto status : {"400", "413", "415", "422"}) require(operation.at("responses").as<cx::json::object>().contains(status));
}

void malformed_media_and_semantic_errors() {
    for (unsigned mode = 0; mode != 11; ++mode) {
        App app; unsigned calls = 0; auto source = parts(); auto metadata = fields(); MultipartInputOptions options;
        std::optional<std::string> type = std::string(content_type);
        if (mode == 0) type.reset();
        if (mode == 1) type = "application/json";
        if (mode == 2) type = "multipart/form-data";
        if (mode == 4) source.push_back(source.front()); // Duplicate scalar title.
        if (mode == 5) source.pop_back(); // Missing required upload.
        if (mode == 6) source.front().filename = "text-as-file.txt";
        if (mode == 7) source.push_back({"unknown", bytes("value"), {}, {}, {}});
        if (mode == 8) source.front().body = {std::byte{0xff}};
        if (mode == 9) source.front().content_type = "text/plain; charset=iso-8859-1";
        if (mode == 10) source.front().body = {std::byte{'A'}, std::byte{0}, std::byte{'B'}};
        require(add_multipart(app, route(), std::move(metadata), [&](MultipartInput) { ++calls; return response("not reached"); }, options));
        TestClient client(app);
        const auto result = client.send(request(mode == 3 ? bytes("not a multipart body") : wire(source), type));
        require(result && calls == 0);
        const auto expected = mode <= 1 || mode == 9 ? 415u : mode <= 3 ? 400u : 422u;
        require(result->response.status == expected);
        require(result->response.headers.first("Content-Type") == "application/problem+json");
        const auto text = body_text(result->response);
        require(text.find("form") != text.npos);
        require(text.find("../../raw.bin") == text.npos);
    }
    App app; unsigned calls = 0;
    require(add_multipart(app, route(), fields(), [&](MultipartInput) { ++calls; return response("not reached"); }));
    TestClient client(app);
    auto duplicate = request(wire(parts())); duplicate.header("content-type", std::string(content_type));
    const auto result = client.send(duplicate);
    require(result && result->response.status == 400 && calls == 0);
    require(body_text(result->response).find("duplicate_content_type") != std::string::npos);
}

void actual_parser_and_declared_budgets() {
    for (unsigned mode = 0; mode != 7; ++mode) {
        App app; unsigned calls = 0; auto metadata = fields(); MultipartInputOptions options;
        if (mode == 0) options.parse.max_total_bytes = 1;
        if (mode == 1) options.parse.max_parts = 2;
        if (mode == 2) options.parse.max_file_bytes = 2;
        if (mode == 3) options.parse.max_files = 0;
        if (mode == 4) options.parse.max_values_per_field = 1;
        if (mode == 5) options.parse.max_field_bytes = 2;
        if (mode == 6) metadata[1].max_count = 1;
        require(add_multipart(app, route(), std::move(metadata), [&](MultipartInput) { ++calls; return response("not reached"); }, options));
        TestClient client(app); const auto result = client.send(request(wire(parts())));
        require(result && result->response.status == 413 && calls == 0);
        require(result->response.headers.first("Content-Type") == "application/problem+json");
    }
}

struct TextModel {
    std::string title;
    std::vector<std::string> tag;
    static constexpr auto cx_fields() { return cx::model::fields(
        cx::model::field<&TextModel::title>("title"), cx::model::field<&TextModel::tag>("tag")); }
};
struct NumericModel {
    int number = 0;
    static constexpr auto cx_fields() { return cx::model::fields(cx::model::field<&NumericModel::number>("number")); }
};
void form_model_and_scalar_conversion_use_existing_codecs() {
    App app;
    auto metadata = fields(); metadata.push_back(multipart_text("number", false));
    require(add_multipart(app, route(), std::move(metadata), [](MultipartInput input) {
        auto number = input.field<int>("number");
        if (!number) return parameter_error_response(number.error());
        require(*number == 42);
        return response("scalar");
    }));
    auto source = parts(); source.push_back({"number", bytes("42"), {}, {}, {}});
    TestClient client(app); const auto valid = client.send(request(wire(source))); require(valid && valid->response.status == 201);
    source.back().body = bytes("42x");
    const auto invalid = client.send(request(wire(source)));
    require(invalid && invalid->response.status == 422 && body_text(invalid->response).find("form.number") != std::string::npos);

    App model_app;
    require(add_multipart(model_app, route("model"), fields(), [](MultipartInput input) {
        const auto model = input.text_model<TextModel>();
        if (!model) return multipart_error_response(model.error());
        require(model->title == "hello+%2F" && model->tag == std::vector<std::string>{"one", "two"});
        require(input.file("upload")->bytes.size() == 4);
        return response("model");
    }));
    TestClient models(model_app);
    const auto bound = models.send(request(wire(parts()))); require(bound && body_text(bound->response) == "model");

    App numeric;
    require(add_multipart(numeric, route("numeric"), {multipart_text("number")}, [](MultipartInput input) {
        const auto model = input.text_model<NumericModel>();
        if (!model) return multipart_error_response(model.error());
        return response("not a numeric coercion");
    }));
    TestClient numeric_client(numeric);
    const auto text_number = numeric_client.send(request(wire({{"number", bytes("42"), {}, {}, {}}})));
    require(text_number && text_number->response.status == 422);
}

void filename_metadata_is_owned_and_never_a_storage_path() {
    App app; std::optional<UploadedFile> kept;
    require(add_multipart(app, route(), {multipart_file("upload")}, [&](MultipartInput input) {
        kept = input.file("upload").value(); return response("metadata");
    }));
    const std::vector<RawPart> source{{"upload", bytes("data"), "fallback.bin", "application/octet-stream",
        "; filename*=UTF-8'en'caf%C3%A9.bin"}};
    TestClient client(app); const auto result = client.send(request(wire(source))); require(result && result->response.status == 201);
    require(kept && kept->filename == "caf\xc3\xa9.bin" && kept->ascii_filename == "fallback.bin");
    require(kept->ext_filename == "caf\xc3\xa9.bin" && kept->language == "en" && kept->bytes == bytes("data"));
}

void registration_and_private_handler_errors() {
    App app;
    const auto duplicate = add_multipart(app, route(), {multipart_text("name"), multipart_file("name")},
        [](MultipartInput) { return response("not registered"); });
    require(!duplicate && duplicate.error().code == AppErrorCode::invalid_metadata && app.routes().empty());
    require(add_multipart(app, route(), fields(), [](MultipartInput) -> cx::http::Response { throw std::runtime_error("private upload detail"); }));
    TestClient client(app); const auto result = client.send(request(wire(parts())));
    require(result && result->response.status == 500 && body_text(result->response).find("private upload detail") == std::string::npos);
}
} // namespace

int main() {
    actual_app_owned_text_files_and_schema();
    malformed_media_and_semantic_errors();
    actual_parser_and_declared_budgets();
    form_model_and_scalar_conversion_use_existing_codecs();
    filename_metadata_is_owned_and_never_a_storage_path();
    registration_and_private_handler_errors();
}
