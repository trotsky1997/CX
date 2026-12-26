#pragma once
// SPDX-License-Identifier: Apache-2.0
#include <cx/core/byte_buffer.hpp>

namespace cx::http {

// Narrow local HTTP/1.1 profile, not a general internet HTTP stack.
enum class HttpMethod { get, post };
enum class HttpStatus { ok, incomplete, malformed, unsupported, too_large, trailing_data, transport_error };
struct HttpRequest {
    HttpMethod method=HttpMethod::get;
    unsigned int port=0; // localhost with optional explicit loopback port
    cx::ByteBuffer path;
    cx::ByteBuffer body;
};
struct HttpResponse {
    int status=200;
    cx::ByteBuffer body;
};
struct HttpParseResult {
    HttpStatus status=HttpStatus::incomplete;
    int error_offset=0;
    unsigned int examined=0,header_bytes=0,body_bytes=0,header_fields=0;
};

// Own the wire bytes. Logical extent is checked on all accesses.
class HttpWire {
    unsigned char bytes_[256]{};
    int size_=0;
public:
    [[nodiscard]] static constexpr int maximum_size() noexcept{return 256;}
    [[nodiscard]] int size() const noexcept{return size_;}
    void clear() noexcept{size_=0;}
    [[nodiscard]] bool try_append(unsigned int byte) noexcept{
        if(byte>255u||size_==maximum_size())return false;
        bytes_[size_++]=static_cast<unsigned char>(byte);return true;
    }
    [[nodiscard]] bool try_read(int index,unsigned int& byte) const noexcept{
        if(index<0||index>=size_)return false;
        byte=bytes_[index];return true;
    }
    [[nodiscard]] bool copy_chunk(int offset,int maximum,cx::ByteBuffer& output) const noexcept{
        if(offset<0||offset>size_||maximum<1||maximum>64)return false;
        int count=size_-offset;if(count>maximum)count=maximum;
        if(count>output.capacity())return false;
        cx::ByteBuffer next;
        for(int i=0;i<count;++i)if(!next.try_append(bytes_[offset+i]))return false;
        return output.try_replace(next);
    }
};

namespace local_http_detail {
inline bool path_byte(unsigned int byte,bool first) noexcept {
    if(first)return byte==47u;
    return (byte>=65u&&byte<=90u)||(byte>=97u&&byte<=122u)||
           (byte>=48u&&byte<=57u)||byte==95u||byte==45u;
}
inline unsigned int lower_ascii(unsigned int byte) noexcept {
    return byte>=65u&&byte<=90u?byte+32u:byte;
}
inline bool append_literal(HttpWire& wire,const char* literal) noexcept{
    // Called only with fixed authored protocol constants.
    for(int i=0;literal[i]!=0;++i)if(!wire.try_append(static_cast<unsigned char>(literal[i])))return false;
    return true;
}
inline bool append_decimal(HttpWire& wire,unsigned int value) noexcept{
    unsigned int digits[5];int count=0;
    do{if(count==5)return false;digits[count++]=48u+value%10u;value/=10u;}while(value!=0u);
    while(count>0)if(!wire.try_append(digits[--count]))return false;
    return true;
}
inline bool append_bytes(HttpWire& wire,const cx::ByteBuffer& input) noexcept{
    if(input.size()>HttpWire::maximum_size()-wire.size())return false;
    for(int i=0;i<input.size();++i){
        unsigned int byte=0;
        if(!input.try_read(i,byte)||!wire.try_append(byte))return false;
    }
    return true;
}
inline bool valid_path(const cx::ByteBuffer& path) noexcept {
    if(path.size()<1||path.size()>32)return false;
    for(int i=0;i<path.size();++i){
        unsigned int byte=0;
        if(!path.try_read(i,byte)||!path_byte(byte,i==0))return false;
    }
    return true;
}
inline bool append_common(HttpWire& wire,const cx::ByteBuffer& body) noexcept{
    return append_literal(wire,"Content-Length: ")&&append_decimal(wire,static_cast<unsigned int>(body.size()))&&
           append_literal(wire,"\r\nConnection: close\r\n\r\n")&&append_bytes(wire,body);
}
} // namespace local_http_detail

// Serialization is transactional: only replace output with a complete frame.
[[nodiscard]] inline HttpStatus serialize_request(const HttpRequest& input,HttpWire& output) noexcept{
    using namespace local_http_detail;
    if(input.method!=HttpMethod::get&&input.method!=HttpMethod::post)return HttpStatus::unsupported;
    if(!valid_path(input.path)||input.port>65535u)return HttpStatus::malformed;
    if(input.method==HttpMethod::get&&input.body.size()!=0)return HttpStatus::unsupported;
    HttpWire candidate;
    if(!append_literal(candidate,input.method==HttpMethod::get?"GET ":"POST ")||
       !append_bytes(candidate,input.path)||!append_literal(candidate," HTTP/1.1\r\nHost: localhost"))return HttpStatus::too_large;
    if(input.port!=0u&&(!candidate.try_append(58u)||!append_decimal(candidate,input.port)))return HttpStatus::too_large;
    if(!append_literal(candidate,"\r\n")||!append_common(candidate,input.body))return HttpStatus::too_large;
    output=candidate;return HttpStatus::ok;
}
[[nodiscard]] inline HttpStatus serialize_response(const HttpResponse& input,HttpWire& output) noexcept{
    using namespace local_http_detail;
    const char* line=nullptr;
    if(input.status==200)line="HTTP/1.1 200 OK\r\n";
    else if(input.status==400)line="HTTP/1.1 400 Bad Request\r\n";
    else if(input.status==404)line="HTTP/1.1 404 Not Found\r\n";
    else if(input.status==413)line="HTTP/1.1 413 Content Too Large\r\n";
    else return HttpStatus::unsupported;
    HttpWire candidate;
    if(!append_literal(candidate,line)||!append_common(candidate,input.body))return HttpStatus::too_large;
    output=candidate;return HttpStatus::ok;
}

// Incremental decoder, retaining only a bounded current header line and the
// owned candidate's path/body. Every fed octet is examined once; fragmented
// headers/body are never reparsed. No output is committed before completion.
class HttpDecoder {
    enum class Stage { start, headers, body, done, failed };
    bool request_mode_;
    Stage stage_=Stage::start;
    HttpRequest request_;
    HttpResponse response_;
    HttpParseResult report_;
    char line_[96];
    int line_size_=0,line_start_=0,position_=0,content_length_=0;
    bool cr_=false,host_=false,length_=false,close_=false;

    HttpStatus fail(HttpStatus status,int offset) noexcept{
        stage_=Stage::failed;report_.status=status;report_.error_offset=offset;return status;
    }
    bool equal(int start,int count,const char* literal,bool insensitive=false) const noexcept{
        int n=0;
        while(literal[n]!=0){
            if(n>=count)return false;
            unsigned int a=static_cast<unsigned char>(line_[start+n]);
            unsigned int b=static_cast<unsigned char>(literal[n]);
            if(insensitive){a=local_http_detail::lower_ascii(a);b=local_http_detail::lower_ascii(b);}
            if(a!=b)return false;
            ++n;
        }
        return n==count;
    }
    bool number(int start,int count,unsigned int limit,unsigned int& value) noexcept{
        if(count<=0||(count>1&&line_[start]=='0'))return false;
        unsigned int candidate=0;
        for(int i=0;i<count;++i){
            unsigned int byte=static_cast<unsigned char>(line_[start+i]);
            if(byte<48u||byte>57u)return false;
            candidate=candidate*10u+(byte-48u);
            if(candidate>limit)return false; // prior candidate <=65535
        }
        value=candidate;return true;
    }
    cx::ByteBuffer& body() noexcept{return request_mode_?request_.body:response_.body;}

    HttpStatus start_line() noexcept{
        if(request_mode_){
            int method_end=0;while(method_end<line_size_&&line_[method_end]!=' ')++method_end;
            if(method_end==line_size_)return fail(HttpStatus::malformed,line_start_);
            if(equal(0,method_end,"GET"))request_.method=HttpMethod::get;
            else if(equal(0,method_end,"POST"))request_.method=HttpMethod::post;
            else return fail(HttpStatus::unsupported,line_start_);
            int begin=method_end+1,end=begin;while(end<line_size_&&line_[end]!=' ')++end;
            if(end==begin||end==line_size_)return fail(HttpStatus::malformed,line_start_+begin);
            if(end-begin>32)return fail(HttpStatus::too_large,line_start_+begin+32);
            if(!equal(end+1,line_size_-end-1,"HTTP/1.1"))return fail(HttpStatus::unsupported,line_start_+end+1);
            for(int i=begin;i<end;++i){
                unsigned int byte=static_cast<unsigned char>(line_[i]);
                if(!local_http_detail::path_byte(byte,i==begin))return fail(HttpStatus::malformed,line_start_+i);
                if(!request_.path.try_append(byte))return fail(HttpStatus::too_large,line_start_+i);
            }
        }else{
            if(equal(0,line_size_,"HTTP/1.1 200 OK"))response_.status=200;
            else if(equal(0,line_size_,"HTTP/1.1 400 Bad Request"))response_.status=400;
            else if(equal(0,line_size_,"HTTP/1.1 404 Not Found"))response_.status=404;
            else if(equal(0,line_size_,"HTTP/1.1 413 Content Too Large"))response_.status=413;
            else return fail(HttpStatus::unsupported,line_start_);
        }
        stage_=Stage::headers;return HttpStatus::incomplete;
    }
    HttpStatus header_line() noexcept{
        if(line_size_==0){
            if(!length_||!close_||(request_mode_&&!host_))return fail(HttpStatus::malformed,line_start_);
            if(request_mode_&&request_.method==HttpMethod::get&&content_length_!=0)
                return fail(HttpStatus::unsupported,line_start_);
            if(content_length_==0){stage_=Stage::done;report_.status=HttpStatus::ok;}
            else stage_=Stage::body;
            return report_.status;
        }
        int colon=0;while(colon<line_size_&&line_[colon]!=':')++colon;
        if(colon==0||colon+2>=line_size_||line_[colon+1]!=' ')
            return fail(HttpStatus::malformed,line_start_+colon);
        const int start=colon+2,count=line_size_-start;
        ++report_.header_fields;
        if(equal(0,colon,"Host",true)){
            if(!request_mode_)return fail(HttpStatus::unsupported,line_start_);
            if(host_)return fail(HttpStatus::malformed,line_start_);
            if(equal(start,count,"localhost"))request_.port=0u;
            else if(count>10&&equal(start,9,"localhost")&&line_[start+9]==':'){
                unsigned int port=0;
                if(!number(start+10,count-10,65535u,port)||port==0u)
                    return fail(HttpStatus::malformed,line_start_+start+10);
                request_.port=port;
            }else return fail(HttpStatus::unsupported,line_start_+start);
            host_=true;
        }else if(equal(0,colon,"Content-Length",true)){
            if(length_)return fail(HttpStatus::malformed,line_start_);
            // Distinguish a valid decimal representation exceeding the
            // supported 64-byte content budget from malformed syntax.
            if(count>1&&line_[start]=='0')return fail(HttpStatus::malformed,line_start_+start);
            unsigned int value=0;bool large=false;
            for(int i=0;i<count;++i){
                unsigned int byte=static_cast<unsigned char>(line_[start+i]);
                if(byte<48u||byte>57u)return fail(HttpStatus::malformed,line_start_+start+i);
                if(!large){value=value*10u+byte-48u;if(value>64u)large=true;}
            }
            if(large)return fail(HttpStatus::too_large,line_start_+start);
            content_length_=static_cast<int>(value);length_=true;
        }else if(equal(0,colon,"Connection",true)){
            if(close_)return fail(HttpStatus::malformed,line_start_);
            if(!equal(start,count,"close",true))return fail(HttpStatus::unsupported,line_start_+start);
            close_=true;
        }else return fail(HttpStatus::unsupported,line_start_);
        return HttpStatus::incomplete;
    }
public:
    explicit HttpDecoder(bool request) noexcept:request_mode_(request){}
    [[nodiscard]] HttpStatus status() const noexcept{return report_.status;}
    void report(HttpParseResult& out) const noexcept{out=report_;}

    [[nodiscard]] HttpStatus feed_byte(unsigned int byte) noexcept{
        if(stage_==Stage::failed)return report_.status;
        const int offset=position_++;
        ++report_.examined;
        if(stage_==Stage::done)return fail(HttpStatus::trailing_data,offset);
        if(offset>=HttpWire::maximum_size())return fail(HttpStatus::too_large,offset);
        if(byte>255u)return fail(HttpStatus::malformed,offset);
        report_.error_offset=position_;
        if(stage_==Stage::body){
            if(!body().try_append(byte))return fail(HttpStatus::too_large,offset);
            ++report_.body_bytes;
            if(body().size()==content_length_){stage_=Stage::done;report_.status=HttpStatus::ok;}
            return report_.status;
        }
        if(report_.header_bytes==192u)return fail(HttpStatus::too_large,offset);
        ++report_.header_bytes;
        if(cr_){
            if(byte!=10u)return fail(HttpStatus::malformed,offset);
            HttpStatus next=stage_==Stage::start?start_line():header_line();
            cr_=false;line_size_=0;line_start_=position_;
            return next;
        }
        if(byte==13u){cr_=true;return report_.status;}
        if(byte<32u||byte>126u)return fail(HttpStatus::malformed,offset);
        if(line_size_==96)return fail(HttpStatus::too_large,offset);
        line_[line_size_++]=static_cast<char>(byte);return report_.status;
    }
    [[nodiscard]] HttpStatus feed(const cx::ByteBuffer& chunk) noexcept{
        if(stage_==Stage::failed)return report_.status;
        for(int i=0;i<chunk.size();++i){
            unsigned int byte=0;
            if(!chunk.try_read(i,byte))return fail(HttpStatus::malformed,position_);
            HttpStatus next=feed_byte(byte);
            if(next!=HttpStatus::incomplete&&next!=HttpStatus::ok)return next;
        }
        return report_.status;
    }
    [[nodiscard]] HttpStatus take_request(HttpRequest& output) const noexcept{
        if(!request_mode_)return HttpStatus::unsupported;
        if(report_.status==HttpStatus::ok)output=request_;
        return report_.status;
    }
    [[nodiscard]] HttpStatus take_response(HttpResponse& output) const noexcept{
        if(request_mode_)return HttpStatus::unsupported;
        if(report_.status==HttpStatus::ok)output=response_;
        return report_.status;
    }
};
[[nodiscard]] inline HttpStatus parse_request(const HttpWire& input,HttpRequest& output,HttpParseResult& report) noexcept{
    HttpDecoder decoder(true);
    for(int i=0;i<input.size();++i){
        unsigned int byte=0;if(!input.try_read(i,byte))break;
        HttpStatus next=decoder.feed_byte(byte);if(next!=HttpStatus::incomplete&&next!=HttpStatus::ok)break;
    }
    decoder.report(report);return decoder.take_request(output);
}
[[nodiscard]] inline HttpStatus parse_response(const HttpWire& input,HttpResponse& output,HttpParseResult& report) noexcept{
    HttpDecoder decoder(false);
    for(int i=0;i<input.size();++i){
        unsigned int byte=0;if(!input.try_read(i,byte))break;
        HttpStatus next=decoder.feed_byte(byte);if(next!=HttpStatus::incomplete&&next!=HttpStatus::ok)break;
    }
    decoder.report(report);return decoder.take_response(output);
}
} // namespace cx::http
