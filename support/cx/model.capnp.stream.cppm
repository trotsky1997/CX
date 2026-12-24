// SPDX-License-Identifier: Apache-2.0
module;
#define CX_MODEL_CAPNP_STREAM_BUILDING_MODULE 1
#include <cx/model/capnp_stream.hpp>
#undef CX_MODEL_CAPNP_STREAM_BUILDING_MODULE
export module cx.model.capnp.stream;
export import cx.model.capnp;
export namespace cx::model::capnp {
using stream_impl::StreamReader;
using stream_impl::write_message;
}
