// SPDX-License-Identifier: Apache-2.0
module;
#include <stop_token>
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
#ifdef _WIN32
#include <cwchar>
#endif
#include <deque>
#include <exception>
#include <expected>
#include <filesystem>
#include <functional>
#include <future>
#include <iterator>
#include <limits>
#include <memory>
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
#include <cx/fs/ref.hpp>
#include <cx/fs/temporary.hpp>

export module cx.fs;
export import cx.core;
export import cx.async;

// These handles retain C++ linkage in both the header and module APIs.
export namespace cx::fs {
using ::cx::fs::File;
using ::cx::fs::FileError;
using ::cx::fs::FileErrorCode;
using ::cx::fs::FileOperation;
using ::cx::fs::FileIdentity;
using ::cx::fs::FileIdentityDomain;
using ::cx::fs::SeekOrigin;
using ::cx::fs::WriteMode;
using ::cx::fs::open_read;
using ::cx::fs::open_write;
using ::cx::fs::FileRef;
using ::cx::fs::ContentError;
using ::cx::fs::ContentErrorCode;
using ::cx::fs::ContentOperation;
using ::cx::fs::file;
using ::cx::fs::TemporaryFile;
using ::cx::fs::TemporaryDirectory;
using ::cx::fs::TemporaryError;
using ::cx::fs::TemporaryErrorCode;
using ::cx::fs::TemporaryOperation;
}

#define CX_FS_BUILDING_MODULE 1
export extern "C++" {
#include "cx/fs.hpp"
}
#undef CX_FS_BUILDING_MODULE
