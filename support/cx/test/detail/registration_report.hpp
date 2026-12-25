// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/test/unit.hpp>
#include <map>
#include <string>
#include <string_view>

namespace cx::test::detail {
inline std::string registration_identity(const RegistrationIssue& issue) {
    return issue.info.id.empty() ? stable_id(issue.info.suite,issue.info.name) : issue.info.id;
}
// Ordinal is local to the stable test ID, not the whole report; unrelated
// registration issues cannot rename an existing ID's ordinal.
inline std::string registration_case_name(const RegistrationIssue& issue,
                                            std::map<std::string,std::size_t>& seen) {
    auto id=registration_identity(issue);
    return id+"#registration"+std::to_string(++seen[id]);
}
inline std::string registration_field(std::string_view value) {
    constexpr std::size_t limit=1024;
    if(value.size()<=limit)return std::string(value);
    std::size_t end=limit;
    // Avoid cutting a well-formed UTF-8 scalar at the display budget.
    while(end && (static_cast<unsigned char>(value[end])&0xc0)==0x80)--end;
    return std::string(value.substr(0,end))+"...[truncated]";
}
inline bool registration_source_known(const SourceLocation& loc) {
    return !loc.file.empty() || !loc.function.empty() || loc.line || loc.column;
}
inline std::string registration_details(const RegistrationIssue& issue,std::string_view message) {
    std::string out=registration_field(message);
    out+="\nid: "+registration_field(registration_identity(issue));
    auto source=[&](std::string_view key,const SourceLocation& loc) {
        if(!registration_source_known(loc))return;
        out+="\n";
        out+=key;
        out+=": "+registration_field(loc.file)+":"+std::to_string(loc.line)+":"+std::to_string(loc.column);
        if(!loc.function.empty())out+=" ("+registration_field(loc.function)+")";
    };
    source("source",issue.info.source);
    source("previous source",issue.previous_source);
    return out;
}
} // namespace cx::test::detail
