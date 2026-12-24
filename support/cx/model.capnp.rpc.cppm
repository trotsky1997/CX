// SPDX-License-Identifier: Apache-2.0
module;
#include "cx/model/capnp_rpc.hpp"

export module cx.model.capnp.rpc;
export import cx.model.capnp.binding;
export namespace cx::model::capnp::rpc {
using ::cx::model::capnp::rpc::Error;
using ::cx::model::capnp::rpc::ErrorCode;
using ::cx::model::capnp::rpc::Capability;
using ::cx::model::capnp::rpc::CapabilityId;
using ::cx::model::capnp::rpc::CapabilityTable;
using ::cx::model::capnp::rpc::LocalDispatcher;
using ::cx::model::capnp::rpc::LocalQuestionId;
using ::cx::model::capnp::rpc::LocalRpcSession;
using ::cx::model::capnp::rpc::QuestionId;
using ::cx::model::capnp::rpc::QuestionResult;
using ::cx::model::capnp::rpc::QuestionState;
using ::cx::model::capnp::rpc::Questions;
using ::cx::model::capnp::rpc::LocalEndpoint;
using ::cx::model::capnp::rpc::make_local_pair;
using ::cx::model::capnp::rpc::ServiceMethod;
using ::cx::model::capnp::rpc::ServiceRouter;
using ::cx::model::capnp::rpc::LocalCapnpPipeline;
using ::cx::model::capnp::rpc::PipelinePromiseId;
using ::cx::model::capnp::rpc::PipelineCallId;
using ::cx::model::capnp::rpc::LocalPipeline;
using ::cx::model::capnp::rpc::LocalPipelineId;
using ::cx::model::capnp::rpc::LocalPipelineCall;
using ::cx::model::capnp::rpc::LocalPipelineContinuation;
using ::cx::model::capnp::rpc::CapabilityRefs;
using ::cx::model::capnp::rpc::CapabilityRef;
using ::cx::model::capnp::rpc::RemoteCapabilityRef;
using ::cx::model::capnp::rpc::ReferenceDirection;
using ::cx::model::capnp::rpc::RemoteCapabilityId;
using ::cx::model::capnp::rpc::BatchCall;
using ::cx::model::capnp::rpc::BatchReply;
using ::cx::model::capnp::rpc::call_batch;
using ::cx::model::capnp::rpc::take_pipeline_result;
using ::cx::model::capnp::rpc::decode_pipeline_result;
using ::cx::model::capnp::rpc::consume_pipeline_result;
using ::cx::model::capnp::rpc::then_model_result;
using ::cx::model::capnp::rpc::TypedLocalClient;
using ::cx::model::capnp::rpc::TypedLocalCall;
using ::cx::model::capnp::rpc::consume_typed_local;
using ::cx::model::capnp::rpc::then_typed_local;
using ::cx::model::capnp::rpc::LocalPromiseFanout;
using ::cx::model::capnp::rpc::LocalPromiseFanoutContinuation;
using ::cx::model::capnp::rpc::MethodTableBridge;
using ::cx::model::capnp::rpc::CapabilityReferenceLease;
using ::cx::model::capnp::rpc::make_service_method;
using ::cx::model::capnp::rpc::register_service;
}
export namespace cx::model::capnp::interface_model {
using ::cx::model::capnp::interface_model::Location;
using ::cx::model::capnp::interface_model::Error;
using ::cx::model::capnp::interface_model::Type;
using ::cx::model::capnp::interface_model::Parameter;
using ::cx::model::capnp::interface_model::Method;
using ::cx::model::capnp::interface_model::Interface;
using ::cx::model::capnp::interface_model::Document;
using ::cx::model::capnp::interface_model::ParseLimits;
using ::cx::model::capnp::interface_model::parse;
}
export namespace cx::model::capnp::interface_dispatch {
using ::cx::model::capnp::interface_dispatch::Error;
using ::cx::model::capnp::interface_dispatch::Entry;
using ::cx::model::capnp::interface_dispatch::Table;
using ::cx::model::capnp::interface_dispatch::build;
}
