#pragma once
// SPDX-License-Identifier: Apache-2.0
// Same actual C ABI functions exported by the named Native cx.core module.
// Calls require the selected core-module object (not header-only linkage).
extern "C" bool cx_core_byte_in_range(unsigned int value) noexcept;
extern "C" bool cx_core_capacity_in_range(int value) noexcept;
