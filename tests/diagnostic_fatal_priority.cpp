// SPDX-License-Identifier: Apache-2.0
#include "diagnostic.hpp"
#include <stdexcept>
using namespace cx;
void require(bool c,const char* msg) { if (!c) throw std::runtime_error(msg); }
int main() {
    Json records=Json::array();
    for (int i=0;i<5;++i)
        records.push_back({{"severity","warning"},{"message","ordinary warning "+std::to_string(i)}});
    records.push_back({{"severity","fatal"},{"message","failed fatal one"}});
    records.push_back({{"severity","error"},{"message","failed normal two"}});
    records.push_back({{"severity","fatal error"},{"message","failed fatal three"}});
    const auto copy=records;
    const auto plain=render_diagnostics(records,false);
    require(plain.starts_with("fatal failed fatal one"),"fatal severity not prioritized");
    const auto normal=plain.find("error failed normal two"),last=plain.find("fatal error failed fatal three");
    require(normal!=string::npos&&last!=string::npos&&normal<last&&last<plain.find("ordinary warning 0"),"failure ordering lost");
    require(plain.find("3 more diagnostics")!=string::npos&&plain.find("ordinary warning 2")==string::npos,"display limit changed");
    const auto colored=render_diagnostics(records,true);
    require(colored.find("\033[1;31mfatal\033[0m")!=string::npos&&
         colored.find("\033[1;31mfatal error\033[0m")!=string::npos&&
         colored.find("\033[1;33mwarning\033[0m")!=string::npos,"fatal diagnostic color differs from errors");
    require(records==copy,"renderer rewrote severity records");
}
