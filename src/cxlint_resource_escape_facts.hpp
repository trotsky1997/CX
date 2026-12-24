#pragma once
#include "cxlint.hpp"
#include <span>
namespace cx::lint {
struct LocalAddressEscapeFact {
    std::size_t offset;
    std::string_view slot_name;
    bool exclusive_origin;
};
std::vector<Finding> local_address_escape_findings(std::string_view source,std::span<const LocalAddressEscapeFact> facts);
}
