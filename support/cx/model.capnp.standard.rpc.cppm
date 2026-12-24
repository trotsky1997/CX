// SPDX-License-Identifier: Apache-2.0
module;
#include "cx/model/capnp_rpc_standard_client.hpp"
#include "cx/model/capnp_rpc_standard_dispatch.hpp"
#include "cx/model/capnp_rpc_standard_stream.hpp"
#include "cx/model/capnp_rpc_standard_local_session.hpp"
#include "cx/model/capnp_rpc_result_capability_path.hpp"
export module cx.model.capnp.standard.rpc;
export import cx.model.capnp.rpc;
export namespace cx::model::capnp::rpc::standard {
using ::cx::model::capnp::rpc::standard::MessageKind;
using ::cx::model::capnp::rpc::standard::TargetKind;
using ::cx::model::capnp::rpc::standard::Target;
using ::cx::model::capnp::rpc::standard::CapabilityKind;
using ::cx::model::capnp::rpc::standard::CapabilityDescriptor;
using ::cx::model::capnp::rpc::standard::Payload;
using ::cx::model::capnp::rpc::standard::Bootstrap;
using ::cx::model::capnp::rpc::standard::Finish;
using ::cx::model::capnp::rpc::standard::Release;
using ::cx::model::capnp::rpc::standard::Call;
using ::cx::model::capnp::rpc::standard::RemoteException;
using ::cx::model::capnp::rpc::standard::ReturnKind;
using ::cx::model::capnp::rpc::standard::Return;
using ::cx::model::capnp::rpc::standard::Message;
using ::cx::model::capnp::rpc::standard::encode_message;
using ::cx::model::capnp::rpc::standard::decode_message;
using ::cx::model::capnp::rpc::standard::Questions;
using ::cx::model::capnp::rpc::standard::ClientError;
using ::cx::model::capnp::rpc::standard::ClientErrorCode;
using ::cx::model::capnp::rpc::standard::StandardClient;
using ::cx::model::capnp::rpc::standard::ClientResult;
using ::cx::model::capnp::rpc::standard::StandardLocalSession;
using ::cx::model::capnp::rpc::standard::ResultCapability;
using ::cx::model::capnp::rpc::standard::select_result_capability;
using ::cx::model::capnp::rpc::standard::TypedStandardClient;
using ::cx::model::capnp::rpc::standard::StandardServer;
using ::cx::model::capnp::rpc::standard::ExportedCallResult;
using ::cx::model::capnp::rpc::standard::ExportingCapability;
using ::cx::model::capnp::rpc::standard::PayloadExporter;
using ::cx::model::capnp::rpc::standard::StandardStream;
}
