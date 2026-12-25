// SPDX-License-Identifier: Apache-2.0
module;
#include "cx/core/prelude.hpp"
#include "cx/core/error_report.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <compare>
#include <condition_variable>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <deque>
#include <exception>
#include <filesystem>
#include <functional>
#include <future>
#include <iterator>
#include <limits>
#include <memory>
#include <memory_resource>
#include <mutex>
#include <new>
#include <optional>
#include <ranges>
#include <span>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>


export module cx.core;

export namespace cx {
using ::cx::ReportLimits;
using ::cx::SideEffectStatus;
using ::cx::SideEffectRecord;
using ::cx::ErrorFieldValue;
using ::cx::ErrorField;
using ::cx::ErrorCause;
using ::cx::ErrorReport;
using ::cx::ContextKey;
using ::cx::ContextEntry;
using ::cx::ErrorContext;
using ::cx::ErrorAccumulator;
using ::cx::with_context;
using ::cx::side_effect_status_name;
using ::cx::context_key_name;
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
using ::cx::Unexpected;
using ::cx::BadResultAccess;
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
using ::cx::try_shr;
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

// Additive APIs keep the same entity attachment as ordinary C++ headers.
#define CX_CORE_BUILDING_MODULE 1
export extern "C++" {
#include "cx/core/error_context.hpp"
#include "cx/core/transfer_session.hpp"
#include "cx/core/line_reader.hpp"
#include "cx/core/text_algorithms.hpp"
#include "cx/core/binary.hpp"
#include "cx/core/parse.hpp"
#include "cx/core/utf8_lines.hpp"
}
#undef CX_CORE_BUILDING_MODULE
export extern "C++" {
#include "cx/core/unicode.hpp"
}
export extern "C++" {
#include "cx/core/text_lines.hpp"
}
export extern "C++" {
#include "cx/core/text_builder.hpp"
}
export extern "C++" {
#include "cx/core/encoding.hpp"
}
export extern "C++" {
#include "cx/core/grapheme.hpp"
#include "cx/core/encoding_stream.hpp"
#include "cx/core/transcode_stream.hpp"
}
export extern "C++" {
#include "cx/core/csv.hpp"
#include "cx/core/edit_distance.hpp"
#include "cx/core/duration_parse.hpp"
#include "cx/core/byte_cursor.hpp"
}
export extern "C++" {
#include "cx/core/source_line_index.hpp"
}
export extern "C++" {
#include "cx/core/error_accumulation.hpp"
}
export extern "C++" {
#include "cx/core/owned_text_slice.hpp"
}
export extern "C++" {
#include "cx/core/bounded_number_policy.hpp"
}
export extern "C++" {
#include "cx/core/transfer_progress.hpp"
}

export extern "C++" {
#include "cx/core/transfer_tee.hpp"
#include "cx/core/owned_line_stream.hpp"
}

export extern "C++" {
#include "cx/core/incremental_utf8_text.hpp"
}
export extern "C++" {
#include "cx/core/utf16_stream.hpp"
#include "cx/core/text_line_map.hpp"
#include "cx/core/text_line_selection.hpp"
#include "cx/core/bounded_matrix_view.hpp"
}
