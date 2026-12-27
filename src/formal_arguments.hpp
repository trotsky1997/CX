// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <string>
#include <vector>

namespace cx::formal {
// The one bounded grammar. Also used by the full CLI's catalog metadata
// adapter; the formal execution path never enters generic Arguments.
inline constexpr char command_name[]="strict";
inline constexpr char command_description[]="Run a fresh scoped CXC Strict check or inspect historical proof evidence and source-action inventory";
inline constexpr char observe_name[]="observe";
inline constexpr char check_name[]="check";
inline constexpr char inspect_name[]="inspect";
inline constexpr char compare_name[]="compare";
inline constexpr char rules_name[]="rules";
inline constexpr char inventory_name[]="inventory";
inline constexpr unsigned inventory_manifest_limit=8;
inline constexpr unsigned strict_group_source_limit=32;
inline constexpr char next_option[]="--next";
inline constexpr char cxc_option[]="--cxc";
inline constexpr char out_option[]="--out";
inline constexpr char edition_option[]="--edition";
inline constexpr char include_option[]="--include";
inline constexpr char json_option[]="--json";
inline constexpr char no_exceptions_option[]="--no-exceptions";
inline constexpr char cxc_description[]="Explicit canonical installed PREFIX/bin/cxc";
inline constexpr char out_description[]="New exclusive private evidence directory";
inline constexpr char edition_description[]="C++ edition (observe requires 23)";
inline constexpr char include_description[]="Explicit existing local include directory";
inline constexpr char json_description[]="Machine-readable result (not a reusable proof token)";
inline constexpr char no_exceptions_description[]="Explicit no-language-EH profile for grouped check only";

struct CommandRequest {
    std::string operation,compiler,output,edition="23";
    std::vector<std::string> sources,includes,receipts,manifests;
    bool json=false,next=false,no_exceptions=false;
};
bool historical_operation(const std::string& operation)noexcept;
enum class ParseState { ready,help,invalid };
ParseState parse_arguments(const std::vector<std::string>& args,CommandRequest&,std::string& reason);
std::string help_text();
} // namespace cx::formal
