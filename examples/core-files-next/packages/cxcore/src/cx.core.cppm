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
using ::cx::Path;
using ::cx::PathError;
using ::cx::PathErrorCode;
using ::cx::PathOperation;
using ::cx::Result;
using ::cx::StaticVec;
using ::cx::StaticVecError;
using ::cx::Ring;
using ::cx::RingError;
using ::cx::error_code;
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

export namespace cx::io {
using ::cx::io::Read;
using ::cx::io::default_read_max_bytes;
using ::cx::io::ReadOptions;
using ::cx::io::ReadFailure;
using ::cx::io::ReadError;
using ::cx::io::read_bytes;
using ::cx::io::read_text;
using ::cx::io::TransferFailure;
using ::cx::io::TransferError;
using ::cx::io::read_exact;
using ::cx::io::write_all;
using ::cx::io::write_text;
using ::cx::io::MemoryStreamError;
using ::cx::io::error_code;
using ::cx::io::SpanReader;
using ::cx::io::SpanWriter;
using ::cx::io::TransferOptions;
using ::cx::io::TransferCompletion;
using ::cx::io::TransferReport;
using ::cx::io::CopyFailure;
using ::cx::io::CopyError;
using ::cx::io::transfer;
} // namespace cx::io
