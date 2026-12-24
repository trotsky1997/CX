#include <cx/http/http_local_client.hpp>
#include <cassert>
int main(){
    using namespace cx;using namespace cx::http;
    auto local=Url::parse(*TextView::check("http://127.0.0.1:12345/demo"));
    auto external=Url::parse(*TextView::check("http://example.com/demo"));
    auto local6=Url::parse(*TextView::check("http://[::1]:12345/demo"));
    assert(local&&external&&local6);
    assert(local_http_endpoint(*local)&&local_http_endpoint(*local6)&&!local_http_endpoint(*external));
    assert(!request_local(*external,{}));
    ClientOptions stopped;std::stop_source source;source.request_stop();stopped.cancellation=source.get_token();
    assert(!request_local(*local,{},stopped));
}
