// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_wire_target.hpp>

#include <cassert>
#include <cstdint>
#include <vector>

namespace rpc = cx::model::capnp::rpc::standard;
namespace wire = cx::model::capnp::impl;

// Source-only unit cases. The project test runner can call these functions from
// its existing harness without requiring a test framework in this translation unit.
void capnp_rpc_target_roundtrip_imported() {
    wire::Builder builder;
    rpc::Target original;
    original.kind = rpc::TargetKind::imported;
    original.id = 0x12345678u;

    auto encoded = rpc::encode_target(builder.root(), original);
    assert(encoded);
    auto bytes = builder.finish();
    assert(bytes);
    auto reader = wire::Reader::parse(*bytes);
    assert(reader);
    auto decoded = rpc::decode_target(reader->root());
    assert(decoded);
    assert(decoded->kind == rpc::TargetKind::imported);
    assert(decoded->id == original.id);
    assert(decoded->pointer_fields.empty());
}

void capnp_rpc_target_roundtrip_promised_answer() {
    wire::Builder builder;
    rpc::Target original;
    original.kind = rpc::TargetKind::promised_answer;
    original.id = 42;
    original.pointer_fields = {0, 7, 65535};

    auto encoded = rpc::encode_target(builder.root(), original);
    assert(encoded);
    auto bytes = builder.finish();
    assert(bytes);
    auto reader = wire::Reader::parse(*bytes);
    assert(reader);
    auto decoded = rpc::decode_target(reader->root());
    assert(decoded);
    assert(decoded->kind == rpc::TargetKind::promised_answer);
    assert(decoded->id == original.id);
    assert(decoded->pointer_fields == original.pointer_fields);
}

int main() {
    capnp_rpc_target_roundtrip_imported();
    capnp_rpc_target_roundtrip_promised_answer();
}
