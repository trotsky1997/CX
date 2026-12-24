#include "http_local_client.hpp"
#include <cx/net/endpoint.hpp>
namespace cx::http {
bool local_http_endpoint(const Url& url) noexcept{
    if(url.secure()||!url.port())return false;
    try {
        auto host=url.host();
        std::string endpoint;
        if(host.find(':')!=std::string_view::npos&&!host.starts_with("["))endpoint="["+std::string(host)+"]";
        else endpoint=std::string(host);
        endpoint+=":"+std::to_string(url.port());
        auto view=TextView::check(endpoint);if(!view)return false;
        auto parsed=net::Endpoint::parse(*view);if(!parsed||parsed->scope_id())return false;
        const auto bytes=parsed->address_bytes();
        if(parsed->family()==net::AddressFamily::ipv4)return bytes[0]==std::byte{127};
        for(std::size_t i=0;i<15;++i)if(bytes[i]!=std::byte{})return false;
        return bytes[15]==std::byte{1};
    }catch(...){return false;}
}
Result<Response,ExchangeError> request_local(const Url& url,Request value,ClientOptions options){
    if(!local_http_endpoint(url))return std::unexpected(ExchangeError{ExchangeErrorCode::invalid_request,"numeric local loopback required",0});
    if(options.read_timeout.count()<=0)options.read_timeout=std::chrono::seconds(5);
    if(options.write_timeout.count()<=0)options.write_timeout=std::chrono::seconds(5);
    return request(url,std::move(value),options);
}
}
