// SPDX-License-Identifier: Apache-2.0
module;
#define CX_MODEL_BUILDING_MODULE 1
#include "cx/model.hpp"
#undef CX_MODEL_BUILDING_MODULE

export module cx.model;
export namespace cx::model {
#include "cx/model/names.inc"
}
