#include "cxlint_resource_escape_facts.hpp"
#include <array>
#include <cassert>
int main(){
    using namespace cx::lint;
    const std::string source="int* f(){int x;return &x;}";
    const std::array<LocalAddressEscapeFact,2> facts{{{15,"x",true},{2,"other",false}}};
    auto result=local_address_escape_findings(source,facts);
    assert(result.size()==1&&result[0].rule=="cx.lifetime.return-local-address"&&result[0].offset==15);
}
