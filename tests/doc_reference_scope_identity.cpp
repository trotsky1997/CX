// SPDX-License-Identifier: Apache-2.0
#include "doc_reference.hpp"
#include <stdexcept>
using namespace cx;
using namespace cx::reference;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
int main() {
    Request request;request.symbol="geometry::area";request.source="api";
    Index index{request,parse_query(request.symbol),fs::current_path()};
    const auto add=[&](const char* pkg,const char* module,const char* usr,const char* source_index) {
        index.add("geometry::area","Function","int area(int x)","doc",{
            {"kind","api"},{"file","shared.hpp"},{"line",8},{"column",3},{"index",source_index}
        },{{"package",pkg},{"module",module},{"usr",usr}});
    };
    // Synthetic API rows: same physical declaration and producer USR in
    // distinct owning package/module scopes must remain explicit.
    add("widget","geometry","usr-area","first.json");
    add("widget","geometry","usr-area","duplicate.json");
    require(index.results.size()==1&&index.results[0].at("sources").size()==2,"same scoped duplicate not combined");
    add("other","geometry","usr-area","other.json");
    require(index.results.size()==2,"different package collapsed");
    add("widget","geometry_extra","usr-area","module.json");
    require(index.results.size()==3,"different module collapsed");
    add("widget","geometry","usr-other-area","overload.json");
    require(index.results.size()==4,"distinct USR in same scope collapsed");
    require(index.results[0].at("package")=="widget"&&index.results[0].at("module")=="geometry","first scope changed");
    require(index.results[1].at("package")=="other"&&index.results[1].at("module")=="geometry","second scope lost");
    require(index.results[2].at("package")=="widget"&&index.results[2].at("module")=="geometry_extra","third scope lost");
    require(index.results[3].at("usr")=="usr-other-area","overload identity lost");
    for(const auto& row:index.results)require(row.at("qualified")=="geometry::area"&&row.at("signature")=="int area(int x)","original symbol/description altered");
}
