// SPDX-License-Identifier: Apache-2.0
#include "editor_protocol.hpp"
#include <sstream>
#include <stdexcept>
#include <iostream>

namespace {
using namespace cx;
using namespace cx::editor;

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

void fail_frame(const string& source, const string& code, WireOptions options = {}) {
    std::istringstream input(source);
    try { (void)read_message(input, options); }
    catch (const internal::Failure& failure) {
        require(failure.code == code, "unexpected structured wire failure");
        return;
    }
    throw std::runtime_error("malformed wire input was accepted");
}

void normal_frames() {
    std::stringstream stream;
    const Json typed{{"text", "UTF-8: \xf0\x9f\x98\x80"}, {"id", 42}};
    write_message(stream, typed);
    write_message(stream, Json(nullptr));
    const auto first = read_message(stream);
    require(first.has_value() && *first == typed, "complete UTF-8 object round trip");
    const auto null = read_message(stream);
    require(null.has_value() && null->is_null(), "JSON null is a frame, not clean EOF");
    require(!read_message(stream), "only clean EOF has no value");
    std::istringstream explicit_headers("cOnTeNt-LeNgTh:\t2\r\nContent-Type: application/json; charset=\"utf-8\"\r\nX-Extension: value\r\n\r\n{}");
    const auto object = read_message(explicit_headers);
    require(object.has_value() && object->is_object(), "ASCII case-insensitive header and UTF-8 type");
}

void limits() {
    std::istringstream exact("Content-Length: 2\r\n\r\n{}");
    const auto result = read_message(exact, {21, 2});
    require(result && result->is_object(), "exact header/payload limits accept complete frame");
    fail_frame("Content-Length: 2\r\n\r\n{}", "editor.wire.header_too_large", {20, 2});
    fail_frame("Content-Length: 2\r\n\r\n{}", "editor.wire.message_too_large", {21, 1});
    fail_frame("Content-Length: 2\r\nContent-Length: 2\r\n\r\n{}", "editor.wire.duplicate_content_length");
    fail_frame("Content-Length: 3\r\n\r\n{}", "editor.wire.incomplete_frame");
    fail_frame("Content-Length: 2\r\n", "editor.wire.incomplete_frame");
    fail_frame("Content-Length: 2\n\n{}", "editor.wire.invalid_header_crlf");
    fail_frame("Content-Length: 0\r\n\r\n", "editor.wire.invalid_json");
    fail_frame("Content-Length: 2\r\n\r\n\xc3\x28", "editor.wire.invalid_json");
}
}

int main() {
    try { normal_frames(); limits(); }
    catch (const std::exception& error) {
        std::cerr << error.what() << "\n";
        return 1;
    }
    return 0;
}
