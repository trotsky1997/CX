// SPDX-License-Identifier: Apache-2.0
#include "doc_reference.hpp"
#include <stdexcept>
using namespace cx;
using namespace cx::reference;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
int main(){
    const auto lookup=[](const char* query) {
        Request request;request.symbol=query;request.source="api";
        Index index{request,parse_query(request.symbol),fs::current_path()};
        const auto add=[&](const char* signature,int line,const char* usr){
            index.add("scope::f","Function",signature,"",{{"kind","api"},{"file","fixture.hpp"},{"line",line}},{{"usr",usr}});
        };
        // Lexical written signatures, not compiler-generated exports.
        add("void f(long)",1,"long");
        add("void f(long unsigned)",2,"unsigned");
        add("void f(long unsigned value)",3,"unsigned-named");
        add("void f(long signed)",4,"signed-written");
        add("void f(long signed value)",5,"signed-named");
        return index.results;
    };
    const auto ids=[](const Json& rows){
        Strings result;for(const auto& r:rows)result.push_back(r.at("usr").get<string>());return result;
    };
    require(ids(lookup("scope::f(long)"))==Strings{"long"},"long matched distinct unsigned or signed written spelling");
    require(ids(lookup("scope::f(long unsigned)"))==Strings{"unsigned","unsigned-named"},"unsigned spelling or named parameter mismatch");
    require(ids(lookup("scope::f(long signed)"))==Strings{"signed-written","signed-named"},"signed spelling or named parameter mismatch");
    require(ids(lookup("scope::f"))==Strings{"long","unsigned","unsigned-named","signed-written","signed-named"},"unqualified-parameters selection changed");
}
