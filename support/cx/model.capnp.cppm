// SPDX-License-Identifier: Apache-2.0
module;
#define CX_MODEL_CAPNP_BUILDING_MODULE 1
#include <cx/model/capnp.hpp>
#define CX_MODEL_CAPNP_POINTER_COPY_BUILDING_MODULE 1
#include <cx/model/capnp_pointer_copy.hpp>
#undef CX_MODEL_CAPNP_POINTER_COPY_BUILDING_MODULE
#define CX_MODEL_CAPNP_SEQUENCE_BUILDING_MODULE 1
#include <cx/model/capnp_message_sequence.hpp>
#undef CX_MODEL_CAPNP_SEQUENCE_BUILDING_MODULE
#undef CX_MODEL_CAPNP_BUILDING_MODULE
export module cx.model.capnp;
export namespace cx::model::capnp {
#include <cx/model/capnp/names.inc>
using pointer_copy_impl::copy;
using sequence_impl::MessageSequence;
}
