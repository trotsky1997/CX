// SPDX-License-Identifier: Apache-2.0
module;
#include "cx/core.hpp"

export module cx.core;

export namespace cx {
using ::cx::Bounded;
using ::cx::Buffer;
using ::cx::Bytes;
using ::cx::CoreOperation;
using ::cx::Error;
using ::cx::ErrorCode;
using ::cx::MutableBytes;
using ::cx::Result;
using ::cx::Text;
using ::cx::TextError;
using ::cx::TextErrorCode;
using ::cx::TextOperation;
using ::cx::TextView;
using ::cx::at;
using ::cx::integer;
using ::cx::ok;
using ::cx::slice;
using ::cx::try_add;
using ::cx::try_at;
using ::cx::try_cast;
using ::cx::try_div;
using ::cx::try_mod;
using ::cx::try_mul;
using ::cx::try_shl;
using ::cx::try_sub;
} // namespace cx
