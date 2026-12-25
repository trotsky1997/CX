#include "cxlint_resource_escape_facts.hpp"
#include <array>
#include <cassert>
int main(){
    using namespace cx::lint;
    const std::string source="int* f(){int x;return &x;}";
    const std::array<LocalAddressEscapeFact,2> facts{{{15,"x",true},{2,"other",false}}};
    auto result=local_address_escape_findings(source,facts);
    assert(result.size()==1&&result[0].rule=="cx.lifetime.return-local-address"&&result[0].offset==15);
    // Provider byte points must be scalar boundaries in the owning source.
    const std::string unicode = "// \xc3\xa9\nint* f(){return p;}";
    const auto lead = unicode.find("\xc3\xa9");
    const auto ret = unicode.find("return");
    const std::array<LocalAddressEscapeFact,4> placed{{
        {lead+1,"mid-scalar",true},
        {unicode.size()+1,"outside",true},
        {lead,"scalar-start",true},
        {ret,"return-point",true}
    }};
    auto projected = local_address_escape_findings(unicode, placed);
    assert(projected.size()==2 && projected[0].offset==lead && projected[1].offset==ret);
    assert(!projected[0].edit && !projected[1].edit);

}
