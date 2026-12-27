// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "formal_receipt_text.hpp"
#include "formal_report_json.hpp"

namespace cx::formal {
inline constexpr char grouped_expected_scope[]="grouped-expected-closed-program-v1";
inline constexpr char grouped_expected_ownership_schema[]="cxc.native-grouped-expected-ownership.v1";
struct Diagnostics {
    Text raw="[]";
    Texts lines;
};
struct Observation {
    Text proof;
    Texts lines;
    bool complete=false;
    bool refused=false;
};
struct SafetyEvidence {
    Text raw;
    Diagnostics diagnostics;
    bool accepted=false,unsupported=false,grouped_expected=false;
    std::uint64_t object_bytes=0;
};
bool version_report(View,Text& version);
bool sdk_report(View,const Text& prefix,const Text& driver,const Text& version,std::uint64_t driver_extent);
bool observation_report(View,const Texts& sources,Observation&);
// Shape only; fresh callers independently bind actual producer rc, profile and object.
bool validate_safety_summary(const formal_json::Document&,formal_json::Node,bool accepted,
    std::size_t diagnostics,std::size_t discharged,bool expected_allowed,bool& expected);
bool safety_report(View,int edition,SafetyEvidence&,bool expected_allowed=false);
bool grouped_expected_ownership_report(View,const Texts&,int edition,const Text& object,std::uint64_t bytes,View safety);
bool ownership_report(View,const Texts& sources,int edition,const Text& object,std::uint64_t bytes,View safety);
bool typed_report(View,const Text& source,int edition);
bool diagnostic_report(View,const Text& source,bool success,Diagnostics&);
}
