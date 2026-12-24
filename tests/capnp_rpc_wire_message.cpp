// SPDX-License-Identifier: Apache-2.0
#include "cx/model/capnp_rpc_wire_message.hpp"

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <variant>

using namespace cx::model::capnp::rpc::standard;

int main() {
    // Exercise the shared Message envelope with each arm whose fields are
    // represented directly by the supplied contract.
    const Message messages[] = {
        Bootstrap{17},
        Finish{23, false, true},
        Release{31, 4},
        RemoteException{"remote failure", 2}
    };

    for (const auto& message : messages) {
        auto encoded = encode_message(message);
        assert(encoded);
        auto decoded = decode_message(encoded->bytes());
        assert(decoded);
        assert(decoded->index() == message.index());

        if (const auto* value = std::get_if<Bootstrap>(&message)) {
            const auto& roundtrip = std::get<Bootstrap>(*decoded);
            assert(roundtrip.question == value->question);
        } else if (const auto* value = std::get_if<Finish>(&message)) {
            const auto& roundtrip = std::get<Finish>(*decoded);
            assert(roundtrip.question == value->question);
            assert(roundtrip.release_result_caps == value->release_result_caps);
            assert(roundtrip.early_cancellation_workaround == value->early_cancellation_workaround);
        } else if (const auto* value = std::get_if<Release>(&message)) {
            const auto& roundtrip = std::get<Release>(*decoded);
            assert(roundtrip.id == value->id);
            assert(roundtrip.reference_count == value->reference_count);
        } else {
            const auto& value = std::get<RemoteException>(message);
            const auto& roundtrip = std::get<RemoteException>(*decoded);
            assert(roundtrip.reason == value.reason);
            assert(roundtrip.type == value.type);
        }
    }
}
