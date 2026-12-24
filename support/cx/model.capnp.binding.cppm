// SPDX-License-Identifier: Apache-2.0
module;
#define CX_MODEL_CAPNP_BINDING_BUILDING_MODULE 1
#include <cx/model/capnp_model.hpp>
#undef CX_MODEL_CAPNP_BINDING_BUILDING_MODULE
export module cx.model.capnp.binding;
export import cx.model;
export import cx.model.capnp;
export namespace cx::model::capnp {
#include <cx/model/capnp/binding_names.inc>
}
