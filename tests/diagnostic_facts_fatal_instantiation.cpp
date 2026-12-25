// SPDX-License-Identifier: Apache-2.0
#include "diagnostic.hpp"
#include <fstream>
#include <stdexcept>
using namespace cx;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
int main(int argc,char**argv) {
    require(argc==2,"fixture cwd");
    const Path cwd=fs::absolute(path(argv[1])).lexically_normal();
    const Path input=cwd/"module.cpp";
    const Path sidecar=cwd/"facts.jsonl";
    const Json loc={{"file","module.cpp"},{"line",8},{"column",2},{"columnUnit","byte"}};
    const Json frame={{"location",loc},{"name","instantiate"},{"owner","Widget"}};
    const auto run=[&](const char* raw_severity,const char* row_severity,Json frames){
        const Json raw={{"schema","cxc.diagnostic-facts.v1"},{"kind","diagnostic"},{"ordinal",1},
            {"severity",raw_severity},{"location",loc},{"instantiations",std::move(frames)},
            {"facts",Json::array({{{"kind","conversion"},{"actualType","int"},{"expectedType","Widget"}}})}};
        std::ofstream s(sidecar,std::ios::binary|std::ios::trunc);s<<raw.dump()<<'\n';s.close();
        require(bool(s),"sidecar written");
        const Json original={{"source",u8(input)},{"line",8},{"severity",row_severity},{"message","original diagnostic"}};
        Json rows=Json::array({original});
        join_diagnostic_facts(sidecar,cwd,input,rows);
        require(rows.size()==1&&rows[0].at("message")==original.at("message")&&rows[0].at("severity")==original.at("severity"),"original diagnostic changed");
        return rows[0];
    };
    for(const auto* raw:{"error","fatal","fatal error"}){
        const auto r=run(raw,"error",Json::array({frame}));
        require(r.at("frontendOrdinal")==1&&r.at("fact").at("actualType")=="int","valid facts lost");
        require(r.contains("instantiation")&&r.contains("operation"),"error severity instantiation lost");
        require(r.at("instantiation").at("source")==u8(input)&&r.at("instantiation").at("line")==8&&
            r.at("instantiation").at("column")==2&&r.at("instantiation").at("columnUnit")=="byte","location not preserved");
        require(r.at("operation").at("name")=="instantiate"&&r.at("operation").at("owner")=="Widget","operation identity lost");
    }
    for(const auto* severity:{"warning","note"}){
        const auto r=run(severity,severity,Json::array({frame}));
        require(r.contains("frontendOrdinal")&&!r.contains("instantiation")&&!r.contains("operation"),"non-error gained instantiation");
    }
    auto system=frame;system["location"]["system"]=true;
    auto other=frame;other["location"]["file"]="other.cpp";
    auto substitution=frame;substitution["substitution"]=true;
    auto invalid=frame;invalid["location"]["columnUnit"]="display";
    auto r=run("fatal","fatal error",Json::array({system,other,substitution,invalid}));
    require(r.contains("frontendOrdinal")&&!r.contains("instantiation")&&!r.contains("operation"),"unowned/invalid frame attached");
    r=run("fatal error","warning",Json::array({frame}));
    require(!r.contains("frontendOrdinal")&&!r.contains("instantiation"),"severity mismatch grouped");
}
