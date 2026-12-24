// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_rpc_wire_contract.hpp"

// Return and RemoteException codecs are declared in the shared wire contract.
namespace cx::model::capnp::rpc::standard {
wire::Result<void> encode_exception(wire::PointerBuilder, const RemoteException&);
wire::Result<RemoteException> decode_exception(wire::PointerReader);
wire::Result<void> encode_return(wire::PointerBuilder, const Return&, wire::Limits);
wire::Result<Return> decode_return(wire::PointerReader, wire::Limits);
}
