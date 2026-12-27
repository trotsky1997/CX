// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <string>
#include <vector>

namespace cx::formal {
// The one bounded grammar. Also used by the full CLI's catalog metadata
// adapter; the formal execution path never enters generic Arguments.
inline constexpr char command_name[]="formal";
inline constexpr char command_description[]="Run a fresh bounded CXC formal observation or scoped Strict check";
inline constexpr char observe_name[]="observe";
inline constexpr char strict_name[]="strict";
inline constexpr char cxc_option[]="--cxc";
inline constexpr char out_option[]="--out";
inline constexpr char edition_option[]="--edition";
inline constexpr char include_option[]="--include";
inline constexpr char json_option[]="--json";
inline constexpr char cxc_description[]="Explicit canonical installed PREFIX/bin/cxc";
inline constexpr char out_description[]="New exclusive private evidence directory";
inline constexpr char edition_description[]="C++ edition (observe requires 23)";
inline constexpr char include_description[]="Explicit existing local include directory";
inline constexpr char json_description[]="Machine-readable task output (not a reusable proof token)";

struct CommandRequest {
    std::string operation,compiler,output,edition="23";
    std::vector<std::string> sources,includes;
    bool json=false;
};
enum class ParseState { ready,help,invalid };
ParseState parse_arguments(const std::vector<std::string>& args,CommandRequest&,std::string& reason);
std::string help_text();
} // namespace cx::formal
