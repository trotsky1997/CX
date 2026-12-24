// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cxdbg_dwarf_die_index.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace cx::debug {

enum class DwarfFrameLocalsStatus {
    ok,
    invalid_index,
    subprogram_not_found,
    ambiguous_subprogram
};

enum class DwarfLocalEncoding {
    unknown,
    signed_integer,
    unsigned_integer,
    boolean,
    floating_point
};

struct DwarfFrameLocal {
    std::string name;
    std::string type_name;
    std::optional<std::uint64_t> size;
    DwarfLocalEncoding encoding = DwarfLocalEncoding::unknown;
    std::optional<std::int64_t> frame_offset;
    // Empty when frame_offset is available. Offsets are relative to RBP.
    std::string unavailable_reason;
};

struct DwarfFrameLocalsPlan {
    DwarfFrameLocalsStatus status = DwarfFrameLocalsStatus::ok;
    std::optional<std::uint64_t> subprogram_offset;
    std::vector<DwarfFrameLocal> locals;
};

// Plans locations for direct, named parameters and variables of one subprogram.
// The caller must supply the link-time PC of an owned Linux x86-64 C/C++ frame.
// No process state is accessed. Nested scopes and location lists are not evaluated.
DwarfFrameLocalsPlan plan_dwarf_frame_locals(const DwarfDieIndexResult& index,
                                             std::uint64_t link_time_pc);

} // namespace cx::debug
