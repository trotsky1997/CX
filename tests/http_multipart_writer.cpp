// SPDX-License-Identifier: Apache-2.0

#include "cx/http/multipart_writer.hpp"

#include <cassert>
#include <cstddef>
#include <string_view>
#include <vector>

namespace {

std::span<const std::byte> bytes(std::string_view text) {
    return {reinterpret_cast<const std::byte*>(text.data()), text.size()};
}

std::string_view text(std::span<const std::byte> data) {
    return {reinterpret_cast<const char*>(data.data()), data.size()};
}

} // namespace

int main() {
    using namespace cx::http;

    const auto field_body = bytes("Ada Lovelace");
    const auto file_body = bytes("first\r\nsecond\0binary");
    const MultipartWritePart input[] = {
        {"author", std::nullopt, std::nullopt, field_body},
        {"upload", std::string("notes.txt"), std::string("text/plain"), file_body},
    };

    auto message = write_multipart(input, "cx-boundary-42");
    assert(message);
    assert(message->content_type == "multipart/form-data; boundary=cx-boundary-42");

    auto parsed = parse_multipart(message->body, "cx-boundary-42");
    assert(parsed);
    assert(parsed->size() == 2);

    auto first_disposition = part_content_disposition((*parsed)[0]);
    assert(first_disposition && first_disposition->has_value());
    assert((*first_disposition)->type == "form-data");
    assert((*first_disposition)->name == std::optional<std::string>("author"));
    assert(!(*first_disposition)->filename);
    assert(text((*parsed)[0].body) == "Ada Lovelace");

    auto second_disposition = part_content_disposition((*parsed)[1]);
    assert(second_disposition && second_disposition->has_value());
    assert((*second_disposition)->name == std::optional<std::string>("upload"));
    assert((*second_disposition)->filename == std::optional<std::string>("notes.txt"));
    assert((*parsed)[1].headers.first("Content-Type") == std::optional<std::string_view>("text/plain"));
    assert((*parsed)[1].body == std::vector<std::byte>(file_body.begin(), file_body.end()));

    MultipartWriteOptions small_limit;
    small_limit.max_output_bytes = 8;
    auto too_large = write_multipart(input, "cx-boundary-42", small_limit);
    assert(!too_large);
    assert(too_large.error().code == MultipartWriteError::Code::output_too_large);

    const auto colliding_body = bytes("prefix\r\n--cx-boundary-42\r\nsuffix");
    const MultipartWritePart colliding[] = {
        {"field", std::nullopt, std::nullopt, colliding_body},
    };
    auto collision = write_multipart(colliding, "cx-boundary-42");
    assert(!collision);
    assert(collision.error().code == MultipartWriteError::Code::boundary_collision);

    auto invalid_boundary = write_multipart(input, "bad boundary");
    assert(!invalid_boundary);
    assert(invalid_boundary.error().code == MultipartWriteError::Code::invalid_boundary);
}
