// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "formal_receipt_text.hpp"
#include "formal_report_json.hpp"

namespace cx::formal {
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
    bool accepted=false,unsupported=false;
    std::uint64_t object_bytes=0;
};
bool version_report(View,Text& version);
bool sdk_report(View,const Text& prefix,const Text& driver,const Text& version,std::uint64_t driver_extent);
bool observation_report(View,const Texts& sources,Observation&);
bool safety_report(View,int edition,SafetyEvidence&);
bool ownership_report(View,const Texts& sources,int edition,const Text& object,std::uint64_t bytes,View safety);
bool typed_report(View,const Text& source,int edition);
bool diagnostic_report(View,const Text& source,bool success,Diagnostics&);
}
