// SPDX-License-Identifier: Apache-2.0
// Clang's CUDA wrapper re-enters this file for different device passes. Do not
// add an include guard. MinGW provides the GNU math ABI, not the MSVC intrinsics.
// Keep this change local to the vendor math header, including macro restoration.
#if defined(__clang__) && defined(__CUDA__) && defined(__MINGW32__)
#pragma push_macro("_WIN32")
#pragma push_macro("__isinf")
#undef _WIN32
#define __isinf(x) __builtin_isinf(x)
#include_next <crt/math_functions.hpp>
#pragma pop_macro("__isinf")
#pragma pop_macro("_WIN32")
#else
#include_next <crt/math_functions.hpp>
#endif
