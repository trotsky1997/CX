// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifdef OWNED_MATH_BUILD
#define OWNED_MATH_API __declspec(dllexport)
#else
#define OWNED_MATH_API __declspec(dllimport)
#endif

#ifdef __cplusplus
extern "C" {
#endif

// Returns the sum of the two inputs.
OWNED_MATH_API int owned_math_add(int left, int right);

#ifdef __cplusplus
}
#endif
