#include "cxlint_resource_escape_facts.hpp"
namespace cx::lint {
std::vector<Finding> local_address_escape_findings(std::string_view source,std::span<const LocalAddressEscapeFact> facts){
    std::vector<Finding> result;
    for(const auto& fact:facts){
        if(!fact.exclusive_origin||fact.offset>source.size())continue;
        if (fact.offset < source.size() &&
            (static_cast<unsigned char>(source[fact.offset]) & 0xc0) == 0x80)
            continue;
        Finding item;
        item.rule="cx.lifetime.return-local-address";
        item.severity=Severity::warning;
        item.offset=fact.offset;item.length=0;
        item.message="Returned pointer originates from automatic local storage";
        if(!fact.slot_name.empty())item.message+=" ("+std::string(fact.slot_name)+")";
        result.push_back(std::move(item));
    }
    return result;
}
}
