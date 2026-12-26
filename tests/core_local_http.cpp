// SPDX-License-Identifier: Apache-2.0
#include <cx/http/local_http.hpp>
#include <cassert>
#include <cstdio>
using namespace cx::http;
HttpWire wire(const char* text){HttpWire w;for(int i=0;text[i]!=0;++i)assert(w.try_append(static_cast<unsigned char>(text[i])));return w;}
cx::ByteBuffer bytes(const char* text){cx::ByteBuffer b;for(int i=0;text[i]!=0;++i)assert(b.try_append(static_cast<unsigned char>(text[i])));return b;}
int main(){
    HttpRequest request;request.method=HttpMethod::post;request.path=bytes("/echo");request.port=32123;
    assert(request.body.try_append(0)&&request.body.try_append(255)&&request.body.try_append(42));
    HttpWire encoded;assert(serialize_request(request,encoded)==HttpStatus::ok);
    HttpRequest decoded;HttpParseResult result;
    assert(parse_request(encoded,decoded,result)==HttpStatus::ok&&decoded.port==32123&&decoded.body.size()==3&&
           result.examined==static_cast<unsigned>(encoded.size())&&result.header_fields==3&&result.body_bytes==3);
    unsigned int byte=0;assert(decoded.body.try_read(0,byte)&&byte==0&&decoded.body.try_read(1,byte)&&byte==255);
    HttpDecoder fragmented(true);
    for(int i=0;i<encoded.size();++i){assert(encoded.try_read(i,byte));auto status=fragmented.feed_byte(byte);
        assert(status==(i+1==encoded.size()?HttpStatus::ok:HttpStatus::incomplete));}
    fragmented.report(result);assert(result.examined==static_cast<unsigned>(encoded.size())&&fragmented.take_request(decoded)==HttpStatus::ok);
    const int size=encoded.size();request.path=bytes("/bad/path");
    assert(serialize_request(request,encoded)==HttpStatus::malformed&&encoded.size()==size);
    struct Case {const char* text;HttpStatus status;};
    const Case cases[]={
     {"GET /echo HTTP/1.1\r\nHost: localhost\r\nContent-Length: 65\r\nConnection: close\r\n\r\n",HttpStatus::too_large},
     {"GET /echo HTTP/1.1\r\nHost: localhost\r\nContent-Length: 0\r\nContent-Length: 0\r\nConnection: close\r\n\r\n",HttpStatus::malformed},
     {"GET /echo HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n",HttpStatus::unsupported},
     {"GET /echo HTTP/1.1\nHost: localhost\r\nContent-Length: 0\r\nConnection: close\r\n\r\n",HttpStatus::malformed},
     {"POST /echo HTTP/1.1\r\nHost: localhost\r\nContent-Length: 2\r\nConnection: close\r\n\r\na",HttpStatus::incomplete},
     {"GET /echo HTTP/1.1\r\nHost: localhost\r\nContent-Length: 0\r\nConnection: close\r\n\r\na",HttpStatus::trailing_data},
     {"GET /echo HTTP/1.1\r\nContent-Length: 0\r\nConnection: close\r\n\r\n",HttpStatus::malformed},
     {"GET /echo HTTP/1.1\r\nHost: example.invalid\r\nContent-Length: 0\r\nConnection: close\r\n\r\n",HttpStatus::unsupported},
     {"GET /echo HTTP/1.1\r\nHost: localhost\r\nContent-Length: x\r\nConnection: close\r\n\r\n",HttpStatus::malformed}
    };
    for(const auto& c:cases){HttpWire malformed=wire(c.text);assert(parse_request(malformed,decoded,result)==c.status&&
        decoded.port==32123&&decoded.body.size()==3&&result.examined<=static_cast<unsigned>(malformed.size()));}
    HttpResponse response;response.status=404;assert(response.body.try_append(42));HttpWire output;
    assert(serialize_response(response,output)==HttpStatus::ok);
    HttpResponse answer;assert(parse_response(output,answer,result)==HttpStatus::ok&&answer.status==404&&
        answer.body.try_read(0,byte)&&byte==42&&result.header_fields==2&&result.examined==static_cast<unsigned>(output.size()));
    std::printf("CORE_LOCAL_HTTP_UNIT_PASS malformedCases=%u requestBytes=%d responseBytes=%d\n",
        static_cast<unsigned>(sizeof(cases)/sizeof(cases[0])),size,output.size());
}
