// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_wire_call.hpp>
#include <cstdint>
#include <iostream>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace rpc = ::cx::model::capnp::rpc::standard;
namespace wire = ::cx::model::capnp::impl;

bool check(bool cond, std::string_view message) {
    if (!cond) {
        std::cerr << "FAIL: " << message << '\n';
        return false;
    }
    return true;
}

wire::Result<::cx::Buffer> build_sample_payload_content(std::uint64_t tag, std::string_view label) {
    wire::Builder builder;
    auto s = builder.root().init_struct(wire::StructLayout{1, 1});
    if (!s) return std::unexpected(s.error());
    if (auto r = s->set_scalar<std::uint64_t>(0, tag); !r) return std::unexpected(r.error());
    auto ptr = s->pointer(0);
    if (!ptr) return std::unexpected(ptr.error());
    if (auto r = ptr->set_text(label); !r) return std::unexpected(r.error());
    return builder.finish();
}

bool verify_payload_content(const ::cx::Buffer& content, std::uint64_t expected_tag, std::string_view expected_label) {
    auto reader = wire::Reader::parse(content);
    if (!check(reader.has_value(), "parse payload content")) return false;
    auto s = reader->root().as_struct();
    if (!check(s.has_value(), "payload content root as_struct")) return false;
    auto tag = s->scalar<std::uint64_t>(0);
    if (!check(tag.has_value() && *tag == expected_tag, "payload content scalar preserved")) return false;
    auto label = s->pointer(0).text();
    if (!check(label.has_value() && *label == expected_label, "payload content text preserved")) return false;
    return true;
}

bool test_encode_decode_roundtrip() {
    auto content = build_sample_payload_content(0xfeedfacecafebeefull, "call-arg");
    if (!check(content.has_value(), "build sample payload content")) return false;

    rpc::Call input;
    input.question = 0x12345678u;
    input.target = rpc::Target{rpc::TargetKind::promised_answer, 42u, {1u, 3u}};
    input.interface_id = 0x9e3779b97f4a7c15ull;
    input.method_id = 0x2468u;
    input.no_promise_pipelining = true;
    input.parameters.content = std::move(*content);
    input.parameters.content_is_capability = false;
    input.parameters.capability_index = 0;
    input.parameters.capabilities = {
        rpc::CapabilityDescriptor{rpc::CapabilityKind::sender_hosted, 7u, {}},
        rpc::CapabilityDescriptor{rpc::CapabilityKind::receiver_answer, 9u, {2u}}
    };

    wire::Builder builder;
    auto enc = rpc::encode_call(builder.root(), input);
    if (!check(enc.has_value(), "encode_call succeeds")) return false;

    auto frame = builder.finish();
    if (!check(frame.has_value(), "builder.finish succeeds")) return false;

    auto reader = wire::Reader::parse(*frame);
    if (!check(reader.has_value(), "Reader::parse succeeds")) return false;

    auto raw = reader->root().as_struct();
    if (!check(raw.has_value(), "raw call as_struct")) return false;
    if (!check(raw->layout() == wire::StructLayout{3, 3}, "Call layout is {3,3}")) return false;
    if (!check(raw->scalar<std::uint32_t>(0) == input.question, "raw question bit0")) return false;
    if (!check(raw->scalar<std::uint16_t>(32) == input.method_id, "raw method bit32")) return false;
    if (!check(raw->scalar<std::uint16_t>(48) == 0u, "raw sendResultsTo caller=0 bit48")) return false;
    if (!check(raw->scalar<std::uint64_t>(64) == input.interface_id, "raw interface bit64")) return false;
    if (!check(raw->scalar<bool>(128) == false, "raw allowThirdPartyTailCall bit128 false")) return false;
    if (!check(raw->scalar<bool>(129) == true, "raw noPromisePipelining bit129 true")) return false;
    if (!check(raw->scalar<bool>(130) == false, "raw onlyPromisePipeline bit130 false")) return false;
    if (!check(raw->pointer(2).is_null(), "raw sendResultsTo.thirdParty pointer2 is null")) return false;

    auto decoded = rpc::decode_call(reader->root());
    if (!check(decoded.has_value(), "decode_call succeeds")) return false;
    if (!check(decoded->question == input.question, "decoded question")) return false;
    if (!check(decoded->target.kind == rpc::TargetKind::promised_answer, "decoded target kind")) return false;
    if (!check(decoded->target.id == 42u, "decoded target id")) return false;
    if (!check(decoded->target.pointer_fields == std::vector<std::uint16_t>{1u, 3u}, "decoded target pointer_fields")) {
        return false;
    }
    if (!check(decoded->interface_id == input.interface_id, "decoded interface_id")) return false;
    if (!check(decoded->method_id == input.method_id, "decoded method_id")) return false;
    if (!check(decoded->no_promise_pipelining == true, "decoded no_promise_pipelining")) return false;
    if (!check(decoded->parameters.content_is_capability == false, "decoded content_is_capability")) return false;
    if (!check(decoded->parameters.capabilities.size() == 2, "decoded capabilities size")) return false;
    if (!check(decoded->parameters.capabilities[0].kind == rpc::CapabilityKind::sender_hosted &&
               decoded->parameters.capabilities[0].id == 7u,
               "decoded capability 0")) {
        return false;
    }
    if (!check(decoded->parameters.capabilities[1].kind == rpc::CapabilityKind::receiver_answer &&
               decoded->parameters.capabilities[1].id == 9u &&
               decoded->parameters.capabilities[1].pointer_fields == std::vector<std::uint16_t>{2u},
               "decoded capability 1")) {
        return false;
    }
    return verify_payload_content(decoded->parameters.content, 0xfeedfacecafebeefull, "call-arg");
}

bool test_direct_wire_fixture_decode() {
    auto content = build_sample_payload_content(0xdeadbeefcafebabeull, "fixture");
    if (!check(content.has_value(), "build fixture payload content")) return false;

    rpc::Payload payload;
    payload.content = std::move(*content);

    wire::Builder builder;
    auto s = builder.root().init_struct(wire::StructLayout{3, 3});
    if (!check(s.has_value(), "init direct Call fixture")) return false;
    if (!check(s->set_scalar<std::uint32_t>(0, 99u).has_value(), "set fixture question")) return false;
    if (!check(s->set_scalar<std::uint16_t>(32, 17u).has_value(), "set fixture method")) return false;
    if (!check(s->set_scalar<std::uint16_t>(48, 0u).has_value(), "set fixture sendResultsTo=0")) return false;
    if (!check(s->set_scalar<std::uint64_t>(64, 0x0102030405060708ull).has_value(), "set fixture interface")) {
        return false;
    }
    if (!check(s->set_scalar<bool>(128, false).has_value(), "set fixture allowThirdPartyTailCall")) return false;
    if (!check(s->set_scalar<bool>(129, false).has_value(), "set fixture noPromisePipelining")) return false;
    if (!check(s->set_scalar<bool>(130, false).has_value(), "set fixture onlyPromisePipeline")) return false;

    auto ptr0 = s->pointer(0);
    if (!check(ptr0.has_value(), "fixture pointer0")) return false;
    if (!check(rpc::encode_target(*ptr0, rpc::Target{rpc::TargetKind::imported, 11u, {}}).has_value(),
               "encode fixture target")) {
        return false;
    }
    auto ptr1 = s->pointer(1);
    if (!check(ptr1.has_value(), "fixture pointer1")) return false;
    if (!check(rpc::encode_payload(*ptr1, payload).has_value(), "encode fixture payload")) return false;

    auto frame = builder.finish();
    if (!check(frame.has_value(), "finish direct fixture")) return false;
    auto reader = wire::Reader::parse(*frame);
    if (!check(reader.has_value(), "parse direct fixture")) return false;

    auto decoded = rpc::decode_call(reader->root());
    if (!check(decoded.has_value(), "decode direct Call fixture")) return false;
    if (!check(decoded->question == 99u, "fixture question")) return false;
    if (!check(decoded->method_id == 17u, "fixture method_id")) return false;
    if (!check(decoded->interface_id == 0x0102030405060708ull, "fixture interface_id")) return false;
    if (!check(decoded->no_promise_pipelining == false, "fixture no_promise_pipelining")) return false;
    if (!check(decoded->target.kind == rpc::TargetKind::imported && decoded->target.id == 11u,
               "fixture target")) {
        return false;
    }
    return verify_payload_content(decoded->parameters.content, 0xdeadbeefcafebabeull, "fixture");
}

bool test_reject_noncaller_routing(std::uint16_t discriminant) {
    auto content = build_sample_payload_content(1234ull, "rejected");
    if (!check(content.has_value(), "build payload for noncaller test")) return false;

    rpc::Payload payload;
    payload.content = std::move(*content);

    wire::Builder builder;
    auto s = builder.root().init_struct(wire::StructLayout{3, 3});
    if (!check(s.has_value(), "init noncaller fixture")) return false;
    if (!check(s->set_scalar<std::uint32_t>(0, 5u).has_value(), "set noncaller question")) return false;
    if (!check(s->set_scalar<std::uint16_t>(32, 6u).has_value(), "set noncaller method")) return false;
    if (!check(s->set_scalar<std::uint16_t>(48, discriminant).has_value(), "set noncaller discriminant")) {
        return false;
    }
    if (!check(s->set_scalar<std::uint64_t>(64, 77ull).has_value(), "set noncaller interface")) return false;

    auto ptr0 = s->pointer(0);
    if (!check(ptr0.has_value(), "noncaller pointer0")) return false;
    if (!check(rpc::encode_target(*ptr0, rpc::Target{rpc::TargetKind::imported, 1u, {}}).has_value(),
               "encode noncaller target")) {
        return false;
    }
    auto ptr1 = s->pointer(1);
    if (!check(ptr1.has_value(), "noncaller pointer1")) return false;
    if (!check(rpc::encode_payload(*ptr1, payload).has_value(), "encode noncaller payload")) return false;

    auto frame = builder.finish();
    if (!check(frame.has_value(), "finish noncaller fixture")) return false;
    auto reader = wire::Reader::parse(*frame);
    if (!check(reader.has_value(), "parse noncaller fixture")) return false;

    auto decoded = rpc::decode_call(reader->root());
    if (!check(!decoded.has_value(), "noncaller sendResultsTo must be rejected")) return false;
    if (!check(decoded.error().kind == wire::ErrorCode::invalid_value,
               "noncaller rejection returns invalid_value")) {
        return false;
    }
    return true;
}

}  // namespace

int main() {
    bool ok = true;
    ok = test_encode_decode_roundtrip() && ok;
    ok = test_direct_wire_fixture_decode() && ok;
    ok = test_reject_noncaller_routing(1u) && ok;
    ok = test_reject_noncaller_routing(2u) && ok;
    return ok ? 0 : 1;
}
