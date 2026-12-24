// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/model.hpp>
#include <cassert>
#include <cstdint>
#include <string>
#include <variant>

namespace {

// 1. A small request with an explicit Cap'n Proto wire layout.
struct Request {
    std::uint32_t sequence = 0;
    std::string name;

    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&Request::sequence>("sequence"),
                                 cx::model::field<&Request::name>("name"));
    }
    static constexpr auto cx_capnp() {
        namespace wire = cx::model::capnp::binding_impl;
        return wire::wire_schema({1, 1},
            wire::scalar_field<&Request::sequence>(0, 0, cx::model::field<&Request::sequence>("sequence")),
            wire::pointer_field<&Request::name>(1, 0, cx::model::field<&Request::name>("name")));
    }
};

// 2. JSON frame round trip preserves the envelope and typed fields.
void json_roundtrip() {
    const Request input{42, "worker"};
    auto frame = cx::ipc::make_json_frame(input, cx::ipc::FrameKind::request, 17);
    assert(frame);
    assert(frame->kind == cx::ipc::FrameKind::request);
    assert(frame->format == cx::ipc::PayloadFormat::json);
    assert(frame->id == 17);
    auto output = cx::ipc::decode_json_frame<Request>(*frame);
    assert(output);
    assert(output->sequence == input.sequence && output->name == input.name);
}

// 3. Cap'n Proto frame round trip uses the same owning model.
void capnp_roundtrip() {
    const Request input{91, "compiler"};
    auto frame = cx::ipc::make_capnp_frame(input, cx::ipc::FrameKind::response, 18);
    assert(frame);
    assert(frame->kind == cx::ipc::FrameKind::response);
    assert(frame->format == cx::ipc::PayloadFormat::capnp);
    assert(frame->id == 18);
    auto output = cx::ipc::decode_capnp_frame<Request>(*frame);
    assert(output);
    assert(output->sequence == input.sequence && output->name == input.name);
}

// 4. Format and size errors are distinguishable from model errors.
void frame_rejections() {
    auto frame = cx::ipc::make_json_frame(Request{1, "x"});
    assert(frame);
    auto wrong = cx::ipc::decode_capnp_frame<Request>(*frame);
    assert(!wrong);
    assert(std::get<cx::ipc::ModelFrameError>(wrong.error()) == cx::ipc::ModelFrameError::wrong_format);
    cx::ipc::FrameLimits limits;
    limits.max_payload = 0;
    auto large = cx::ipc::decode_json_frame<Request>(*frame, limits);
    assert(!large);
    assert(std::get<cx::ipc::ModelFrameError>(large.error()) == cx::ipc::ModelFrameError::payload_too_large);
}

// 5. Malformed JSON retains the model's validation error.
void model_rejection() {
    const char invalid[] = "{";
    auto bytes = std::as_bytes(std::span(invalid, sizeof(invalid) - 1));
    cx::ipc::Frame frame{cx::ipc::FrameKind::data, cx::ipc::PayloadFormat::json, 0,
                         cx::Buffer::copy(bytes)};
    auto output = cx::ipc::decode_json_frame<Request>(frame);
    assert(!output);
    assert(std::holds_alternative<cx::model::validation_error>(output.error()));
}

} // namespace

int main() {
    json_roundtrip();
    capnp_roundtrip();
    frame_rejections();
    model_rejection();
}
