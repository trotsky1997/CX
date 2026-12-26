#pragma once
// SPDX-License-Identifier: Apache-2.0
// Current Native Core header closure. Each implementation is the actual
// selected public source from S30-S33, not a host-standard-library alias.
// For the direct Strict storage scope use <cx/core/strict.hpp>; for the
// separately linked named-module scalar ABI use <cx/core/core_scalar_api.hpp>.
#include "core/scalar_result.hpp"
#include "core/resource.hpp"
#include "core/scalar_numeric.hpp"
#include "core/scalar_static_vec.hpp"
#include "core/scalar_ring.hpp"
#include "core/scalar_matrix.hpp"
#include "core/bounded_buffer.hpp"
#include "core/byte_buffer.hpp"
#include "core/byte_text.hpp"
#include "core/bounded_utf8.hpp"
#include "core/scalar_csv.hpp"
#include "core/scalar_regex.hpp"
