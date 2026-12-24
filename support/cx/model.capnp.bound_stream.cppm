// SPDX-License-Identifier: Apache-2.0
module;
#define CX_MODEL_CAPNP_BOUND_STREAM_BUILDING_MODULE 1
#include <cx/model/capnp_bound_stream.hpp>
#undef CX_MODEL_CAPNP_BOUND_STREAM_BUILDING_MODULE
export module cx.model.capnp.bound_stream;
export import cx.model.capnp.binding;
export import cx.model.capnp.stream;
export namespace cx::model::capnp {
using bound_stream_impl::BoundStreamError;
using bound_stream_impl::BoundStreamResult;
using bound_stream_impl::BoundStreamReader;
using bound_stream_impl::write_bound_message;
}
