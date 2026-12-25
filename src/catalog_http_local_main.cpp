// SPDX-License-Identifier: Apache-2.0
#include "catalog_http_local.hpp"
#include <cx/api/runner.hpp>
#include <array>
#include <iostream>
int main(int argc,char** argv){
    // Deliberately loopback-only; no generic --host or server config supplied.
    const bool local=argc==4&&std::string_view(argv[1])=="--publication";
    const bool canonical=argc==6&&std::string_view(argv[1])=="--database"&&std::string_view(argv[3])=="--channel";
    if(!local&&!canonical){
        std::cerr<<"usage: cx-index-local-api --publication LOCAL_ROOT PORT | --database SQLITE_PATH --channel NAME PORT\n";return 2;
    }
    auto endpoint=cx::api::runner_endpoint("127.0.0.1",argv[local?3:5]);
    if(!endpoint){std::cerr<<"invalid local port\n";return 2;}
    cx::api::App app;
    auto added=local?cx_index_local::add_local_catalog_read_routes(app,std::filesystem::path(argv[2]))
                    :cx_index_local::add_sqlite_catalog_current_route(app,std::filesystem::path(argv[2]),argv[4]);
    if(!added)return 2;
    cx::api::RunnerRequest request;request.options.endpoint=*endpoint;request.options.workers=1;
    cx::api::RunnerCallbacks callbacks;
    callbacks.startup=[](const cx::net::Endpoint& bound){
        std::array<char,128> buffer{};auto info=bound.format_into(buffer);
        if(info.written<=buffer.size())std::cout<<"READY "<<std::string(buffer.data(),info.written)<<std::endl;
    };
    auto result=cx::api::run_interruptible(app,request,std::move(callbacks));
    return result?0:1;
}
