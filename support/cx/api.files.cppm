// SPDX-License-Identifier: Apache-2.0
module;
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <expected>
#include <filesystem>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <cx/api/app.hpp>
#include <cx/api/errors.hpp>
#include <cx/fs/ref.hpp>
#include <cx/http/media.hpp>
#include <cx/http/range_file.hpp>
export module cx.api.files;
export import cx.api;
export import cx.fs;
export import cx.http;
export extern "C++" {
#include "cx/api_files.hpp"
}
