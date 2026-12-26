#pragma once
// SPDX-License-Identifier: Apache-2.0
#include <cx/core/bounded_utf8.hpp>
#include <cx/model/model_arena.hpp>

namespace cx {

// Bounded owning JSON wire input/output. No borrowed mutable storage,
// implicit truncation, allocation or NUL-terminated input convention.
class JsonWire {
    unsigned char bytes_[512];
    int size_=0;
    int capacity_=512;
public:
    [[nodiscard]] static constexpr int maximum_capacity() noexcept {return 512;}
    [[nodiscard]] int size() const noexcept {return size_;}
    [[nodiscard]] int capacity() const noexcept {return capacity_;}
    [[nodiscard]] bool try_set_capacity(int n) noexcept {
        if(size_!=0||n<0||n>maximum_capacity())return false;
        capacity_=n;return true;
    }
    [[nodiscard]] bool try_append(unsigned int byte) noexcept {
        if(byte>255u||size_==capacity_)return false;
        bytes_[size_]=static_cast<unsigned char>(byte);++size_;return true;
    }
    [[nodiscard]] bool try_read(int offset,unsigned int& byte) const noexcept {
        if(offset<0||offset>=size_)return false;
        byte=bytes_[offset];return true;
    }
    [[nodiscard]] bool try_replace(const JsonWire& source) noexcept {
        if(source.size_>capacity_)return false;
        for(int i=0;i<source.size_;++i)bytes_[i]=source.bytes_[i];
        size_=source.size_;return true;
    }
    void clear() noexcept {size_=0;}
};

enum class JsonParseStatus : int {
    ok, malformed, truncated, invalid_utf8, invalid_escape, invalid_number,
    duplicate_key, depth_limit, capacity, trailing_input, invalid_model
};
struct JsonParseResult {
    JsonParseStatus status=JsonParseStatus::ok;
    int error_offset=-1;       // byte offset; end==source_bytes when missing
    int source_bytes=0;
    int bytes_examined=0;      // actual wire byte reads, each offset once
    int consumed_bytes=0;
    int nodes=0;               // successfully inserted staged model nodes
    int strings=0;             // completed string tokens, including keys
    int keys=0;
    int escape_sequences=0;   // encountered backslashes inside strings
    int unicode_units=0;       // complete four-hex-digit escape units
    int max_depth=0;           // visited value levels (root=0)
    int text_bytes=0;          // actual staged model text extent
};

enum class JsonSerializeStatus : int {ok,invalid_model,capacity,depth_limit};
struct JsonSerializeResult {
    JsonSerializeStatus status=JsonSerializeStatus::ok;
    int bytes_written=0;      // actual staged output bytes, never partial publish
    int nodes=0;
    int strings=0;            // serialized string tokens, including keys
    int keys=0;
    int escape_sequences=0;
    int max_depth=0;
    int text_bytes=0;         // model text bytes consumed for keys/string/numbers
};

namespace json_detail {
inline bool whitespace(int c) noexcept {return c==32||c==9||c==10||c==13;}
inline bool number_byte(int c) noexcept {
    return (c>=48&&c<=57)||c==45||c==43||c==46||c==69||c==101;
}
inline int hex(int c) noexcept {
    if(c>=48&&c<=57)return c-48;
    if(c>=65&&c<=70)return c-55;
    if(c>=97&&c<=102)return c-87;
    return -1;
}

class Parser {
    const JsonWire& source_;
    ModelArena& arena_;
    JsonParseResult& report_;
    int pos_=0;
    int cached_= -1;
    bool has_cache_=false;

    int peek() noexcept {
        if(!has_cache_) {
            unsigned int byte=0;
            cached_=-1;
            if(source_.try_read(pos_,byte)){cached_=static_cast<int>(byte);++report_.bytes_examined;}
            has_cache_=true;
        }
        return cached_;
    }
    int take() noexcept {
        const int c=peek();
        if(c>=0){++pos_;has_cache_=false;}
        return c;
    }
    void skip() noexcept {while(whitespace(peek()))(void)take();}
    bool fail(JsonParseStatus status,int offset) noexcept {
        if(report_.status==JsonParseStatus::ok){report_.status=status;report_.error_offset=offset;}
        return false;
    }
    bool expect(int byte) noexcept {
        const int c=peek();
        if(c<0)return fail(JsonParseStatus::truncated,pos_);
        if(c!=byte)return fail(JsonParseStatus::malformed,pos_);
        (void)take();return true;
    }
    bool literal(const char* text) noexcept {
        for(int i=0;text[i];++i)
            if(!expect(static_cast<unsigned char>(text[i])))return false;
        return true;
    }
    bool append_byte(ByteBuffer& text,unsigned int byte,int at) noexcept {
        return text.try_append(byte)||fail(JsonParseStatus::capacity,at);
    }
    bool escape_unit(unsigned int& scalar) noexcept {
        unsigned int value=0u;
        for(int i=0;i<4;++i) {
            const int at=pos_;const int c=take();
            if(c<0)return fail(JsonParseStatus::truncated,at);
            const int digit=hex(c);
            if(digit<0)return fail(JsonParseStatus::invalid_escape,at);
            value=(value<<4u)|static_cast<unsigned int>(digit);
        }
        scalar=value;++report_.unicode_units;return true;
    }
    bool escape(ByteBuffer& text,int slash) noexcept {
        ++report_.escape_sequences;
        const int at=pos_;const int c=take();
        if(c<0)return fail(JsonParseStatus::truncated,at);
        switch(c) {
        case 34:case 47:case 92:return append_byte(text,static_cast<unsigned int>(c),slash);
        case 98:return append_byte(text,8u,slash);
        case 102:return append_byte(text,12u,slash);
        case 110:return append_byte(text,10u,slash);
        case 114:return append_byte(text,13u,slash);
        case 116:return append_byte(text,9u,slash);
        case 117:break;
        default:return fail(JsonParseStatus::invalid_escape,at);
        }
        unsigned int value=0;
        if(!escape_unit(value))return false;
        if(value>=0xd800u&&value<=0xdbffu) {
            const int second=pos_;
            if(peek()<0)return fail(JsonParseStatus::truncated,pos_);
            if(take()!=92)return fail(JsonParseStatus::invalid_escape,second);
            ++report_.escape_sequences;
            const int u=pos_;
            if(peek()<0)return fail(JsonParseStatus::truncated,pos_);
            if(take()!=117)return fail(JsonParseStatus::invalid_escape,u);
            unsigned int low=0;
            if(!escape_unit(low))return false;
            if(low<0xdc00u||low>0xdfffu)return fail(JsonParseStatus::invalid_escape,second);
            value=0x10000u+((value-0xd800u)<<10u)+(low-0xdc00u);
        } else if(value>=0xdc00u&&value<=0xdfffu)return fail(JsonParseStatus::invalid_escape,slash);
        return append_utf8_scalar(text,value)||fail(JsonParseStatus::capacity,slash);
    }
    bool raw_scalar(ByteBuffer& text,int lead,int at) noexcept {
        int width=0;
        if(lead>=0xc2&&lead<=0xdf)width=2;
        else if(lead>=0xe0&&lead<=0xef)width=3;
        else if(lead>=0xf0&&lead<=0xf4)width=4;
        else return fail(JsonParseStatus::invalid_utf8,at);
        ByteBuffer scalar;
        if(!scalar.try_append(static_cast<unsigned int>(lead)))return fail(JsonParseStatus::invalid_model,at);
        for(int i=1;i<width;++i) {
            const int raw_at=pos_;
            const int next=take();
            if(next<0||next<0x80||next>0xbf)return fail(JsonParseStatus::invalid_utf8,raw_at);
            if(i==1&&((lead==0xe0&&next<0xa0)||(lead==0xed&&next>=0xa0)||
                      (lead==0xf0&&next<0x90)||(lead==0xf4&&next>0x8f)))
                return fail(JsonParseStatus::invalid_utf8,raw_at);
            if(!scalar.try_append(static_cast<unsigned int>(next)))return fail(JsonParseStatus::invalid_model,at);
        }
        const Utf8DecodeResult decoded=decode_utf8(scalar,0u);
        if(!decoded.valid())return fail(JsonParseStatus::invalid_utf8,at+static_cast<int>(decoded.error_offset));
        return text.try_append_bytes(scalar)||fail(JsonParseStatus::capacity,at);
    }
    bool string(ByteBuffer& text) noexcept {
        if(!expect(34))return false;
        while(true) {
            const int at=pos_;const int c=take();
            if(c<0)return fail(JsonParseStatus::truncated,at);
            if(c==34){++report_.strings;return true;}
            if(c<32)return fail(JsonParseStatus::malformed,at);
            if(c==92){if(!escape(text,at))return false;}
            else if(c<128){if(!append_byte(text,static_cast<unsigned int>(c),at))return false;}
            else if(!raw_scalar(text,c,at))return false;
        }
    }
    bool insert(bool root,ModelHandle parent,bool has_key,const ByteBuffer& key,ModelKind kind,
                bool flag,const ByteBuffer& content,ModelHandle& own,int at,int key_at) noexcept {
        const ModelStatus status=root?arena_.add_root(kind,flag,content,own):
            arena_.append(parent,has_key,key,kind,flag,content,own);
        if(status==ModelStatus::ok){++report_.nodes;return true;}
        if(status==ModelStatus::duplicate_key)return fail(JsonParseStatus::duplicate_key,key_at);
        if(status==ModelStatus::invalid_number)return fail(JsonParseStatus::invalid_number,at);
        if(status==ModelStatus::capacity||status==ModelStatus::exhausted)
            return fail(JsonParseStatus::capacity,at);
        return fail(JsonParseStatus::invalid_model,at);
    }
    bool value(bool root,ModelHandle parent,bool has_key,const ByteBuffer& key,int depth,int key_at) noexcept {
        skip();
        const int at=pos_;const int c=peek();
        if(c<0)return fail(JsonParseStatus::truncated,at);
        if(depth>arena_.depth_limit())return fail(JsonParseStatus::depth_limit,at);
        if(depth>report_.max_depth)report_.max_depth=depth;
        ByteBuffer content;
        ModelKind kind=ModelKind::null_value;bool flag=false;
        if(c==110){if(!literal("null"))return false;}
        else if(c==116){kind=ModelKind::boolean;flag=true;if(!literal("true"))return false;}
        else if(c==102){kind=ModelKind::boolean;if(!literal("false"))return false;}
        else if(c==34){kind=ModelKind::string;if(!string(content))return false;}
        else if(c==45||(c>=48&&c<=57)) {
            kind=ModelKind::number;
            while(number_byte(peek())) {
                if(content.size()==32)return fail(JsonParseStatus::capacity,pos_);
                const int digit_at=pos_;
                const int number_char=take();
                if(!append_byte(content,static_cast<unsigned int>(number_char),digit_at))return false;
            }
        } else if(c==91||c==123){
            kind=c==91?ModelKind::array:ModelKind::object;
            (void)take();
        } else return fail(JsonParseStatus::malformed,at);
        ModelHandle own;
        if(!insert(root,parent,has_key,key,kind,flag,content,own,at,key_at))return false;
        if(kind!=ModelKind::array&&kind!=ModelKind::object)return true;
        const bool object=kind==ModelKind::object;
        const int close=object?125:93;
        skip();
        if(peek()==close){(void)take();return true;}
        while(true) {
            ByteBuffer child_key;int child_key_at=-1;
            if(object) {
                child_key_at=pos_;
                if(!string(child_key))return false;
                ++report_.keys;
                skip();if(!expect(58))return false;
            }
            if(!value(false,own,object,child_key,depth+1,child_key_at))return false;
            skip();
            const int separator=peek();
            if(separator==close){(void)take();return true;}
            if(!expect(44))return false;
            skip();
        }
    }
public:
    Parser(const JsonWire& source,ModelArena& arena,JsonParseResult& report) noexcept
        : source_(source),arena_(arena),report_(report) {}
    bool parse() noexcept {
        ModelHandle none;ByteBuffer no_key;
        if(!value(true,none,false,no_key,0,-1))return false;
        skip();
        if(peek()>=0)return fail(JsonParseStatus::trailing_input,pos_);
        return true;
    }
    [[nodiscard]] int consumed() const noexcept {return pos_;}
};

class Serializer {
    const ModelArena& arena_;
    JsonWire& wire_;
    JsonSerializeResult& report_;
    bool fail(JsonSerializeStatus status) noexcept {
        if(report_.status==JsonSerializeStatus::ok)report_.status=status;
        return false;
    }
    bool byte(unsigned int c) noexcept {
        return wire_.try_append(c)||fail(JsonSerializeStatus::capacity);
    }
    bool literal(const char* text) noexcept {
        for(int i=0;text[i];++i)if(!byte(static_cast<unsigned char>(text[i])))return false;
        return true;
    }
    bool escape(unsigned int c) noexcept {
        ++report_.escape_sequences;
        if(!byte(92u))return false;
        switch(c) {
        case 34u:case 92u:return byte(c);
        case 8u:return byte(98u);
        case 12u:return byte(102u);
        case 10u:return byte(110u);
        case 13u:return byte(114u);
        case 9u:return byte(116u);
        default: {
            const char* digits="0123456789abcdef";
            return byte(117u)&&byte(48u)&&byte(48u)&&
                byte(static_cast<unsigned char>(digits[c>>4u]))&&
                byte(static_cast<unsigned char>(digits[c&15u]));
        }
        }
    }
    bool string(const ByteBuffer& text) noexcept {
        ++report_.strings;
        if(!byte(34u))return false;
        for(int i=0;i<text.size();++i) {
            unsigned int c=0;
            if(!text.try_read(i,c))return fail(JsonSerializeStatus::invalid_model);
            ++report_.text_bytes;
            if(c<32u||c==34u||c==92u){if(!escape(c))return false;}
            else if(!byte(c))return false;
        }
        return byte(34u);
    }
    bool number(const ByteBuffer& text) noexcept {
        for(int i=0;i<text.size();++i){
            unsigned int c=0;
            if(!text.try_read(i,c))return fail(JsonSerializeStatus::invalid_model);
            ++report_.text_bytes;
            if(!byte(c))return false;
        }
        return true;
    }
    bool value(ModelHandle own,int depth) noexcept {
        if(depth>arena_.depth_limit())return fail(JsonSerializeStatus::depth_limit);
        if(depth>report_.max_depth)report_.max_depth=depth;
        ModelKind kind;
        if(arena_.kind(own,kind)!=ModelStatus::ok)return fail(JsonSerializeStatus::invalid_model);
        ++report_.nodes;
        if(kind==ModelKind::null_value)return literal("null");
        if(kind==ModelKind::boolean) {
            bool flag=false;
            if(arena_.boolean(own,flag)!=ModelStatus::ok)return fail(JsonSerializeStatus::invalid_model);
            return literal(flag?"true":"false");
        }
        if(kind==ModelKind::string||kind==ModelKind::number){
            ByteBuffer text;
            const ModelStatus status=kind==ModelKind::string?arena_.string(own,text):arena_.number_text(own,text);
            if(status!=ModelStatus::ok)return fail(JsonSerializeStatus::invalid_model);
            return kind==ModelKind::string?string(text):number(text);
        }
        if(kind!=ModelKind::array&&kind!=ModelKind::object)return fail(JsonSerializeStatus::invalid_model);
        const bool object=kind==ModelKind::object;
        if(!byte(object?123u:91u))return false;
        ModelHandle child;
        ModelStatus status=arena_.first_child(own,child);
        bool first=true;
        while(status==ModelStatus::ok) {
            if(!first&&!byte(44u))return false;
            first=false;
            if(object) {
                ByteBuffer key;
                if(arena_.key(child,key)!=ModelStatus::ok)return fail(JsonSerializeStatus::invalid_model);
                ++report_.keys;
                if(!string(key)||!byte(58u))return false;
            }
            if(!value(child,depth+1))return false;
            ModelHandle next;
            status=arena_.next_sibling(child,next);
            child=next;
        }
        if(status!=ModelStatus::not_found)return fail(JsonSerializeStatus::invalid_model);
        return byte(object?125u:93u);
    }
public:
    Serializer(const ModelArena& arena,JsonWire& wire,JsonSerializeResult& report) noexcept
        : arena_(arena),wire_(wire),report_(report) {}
    bool serialize() noexcept {
        ModelHandle root;
        if(arena_.root(root)!=ModelStatus::ok)return fail(JsonSerializeStatus::invalid_model);
        return value(root,0);
    }
};
}

[[nodiscard]] inline JsonParseStatus parse_json(const JsonWire& source,ModelArena& destination,
                                                 JsonParseResult& report) noexcept {
    report=JsonParseResult{};report.source_bytes=source.size();
    ModelArena staged;
    if(!staged.try_set_limits(destination.node_limit(),destination.text_limit(),destination.depth_limit())){
        report.status=JsonParseStatus::invalid_model;report.error_offset=0;return report.status;
    }
    json_detail::Parser parser(source,staged,report);
    const bool accepted=parser.parse();
    report.consumed_bytes=parser.consumed();report.text_bytes=staged.text_bytes();
    if(accepted&&destination.replace_from(staged)!=ModelStatus::ok) {
        report.status=JsonParseStatus::invalid_model;report.error_offset=report.consumed_bytes;
    }
    return report.status;
}

[[nodiscard]] inline JsonSerializeStatus serialize_json(const ModelArena& source,JsonWire& destination,
                                                         JsonSerializeResult& report) noexcept {
    report=JsonSerializeResult{};
    JsonWire staged;
    if(!staged.try_set_capacity(destination.capacity())) {
        report.status=JsonSerializeStatus::invalid_model;return report.status;
    }
    json_detail::Serializer serializer(source,staged,report);
    const bool accepted=serializer.serialize();
    report.bytes_written=staged.size();
    if(accepted&&!destination.try_replace(staged))report.status=JsonSerializeStatus::invalid_model;
    return report.status;
}
}
