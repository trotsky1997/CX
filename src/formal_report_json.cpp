// SPDX-License-Identifier: Apache-2.0
#include "formal_report_json.hpp"
#include <new>
#include <utility>

namespace cx::formal_json {
namespace {
constexpr std::uint64_t hash_start=14695981039346656037ull,hash_prime=1099511628211ull;
constexpr bool digit(unsigned char c) noexcept {return c>='0'&&c<='9';}
constexpr int hex(unsigned char c) noexcept {
    if(c>='0'&&c<='9')return c-'0';
    if(c>='a'&&c<='f')return c-'a'+10;
    if(c>='A'&&c<='F')return c-'A'+10;
    return -1;
}
std::uint64_t hash_bytes(std::string_view bytes) noexcept {
    std::uint64_t h=hash_start;
    for(std::size_t i=0;i<bytes.size();++i)h=(h^static_cast<unsigned char>(bytes[i]))*hash_prime;
    return h;
}
std::size_t key_slot(std::uint64_t hash,Node parent,std::size_t mask) noexcept {
    auto mixed=hash^(static_cast<std::uint64_t>(parent)*0x9e3779b97f4a7c15ull);
    mixed^=mixed>>33;mixed*=0xff51afd7ed558ccdull;mixed^=mixed>>33;
    return static_cast<std::size_t>(mixed)&mask;
}

// Decodes one canonical UTF-8 byte at a time, never allocates. Both raw
// UTF-8 and escaped Unicode use the same scalar/byte representation.
struct Decoder {
    std::string_view input;
    std::size_t pos;
    std::size_t limit;
    unsigned char pending[4]={};
    unsigned count=0,used=0;
    bool okay=true,closed=false;

    bool fail() noexcept {okay=false;return false;}
    bool hex4(std::uint32_t& cp) noexcept {
        if(limit-pos<4)return fail();
        cp=0;
        for(unsigned i=0;i<4;++i) {
            const int d=hex(static_cast<unsigned char>(input[pos++]));
            if(d<0)return fail();
            cp=cp*16+static_cast<std::uint32_t>(d);
        }
        return true;
    }
    bool emit(std::uint32_t cp,unsigned char& out) noexcept {
        if(cp>0x10ffff||(cp>=0xd800&&cp<=0xdfff))return fail();
        used=0;
        if(cp<=0x7f) {pending[0]=static_cast<unsigned char>(cp);count=1;}
        else if(cp<=0x7ff) {
            pending[0]=static_cast<unsigned char>(0xc0|(cp>>6));
            pending[1]=static_cast<unsigned char>(0x80|(cp&63));count=2;
        } else if(cp<=0xffff) {
            pending[0]=static_cast<unsigned char>(0xe0|(cp>>12));
            pending[1]=static_cast<unsigned char>(0x80|((cp>>6)&63));
            pending[2]=static_cast<unsigned char>(0x80|(cp&63));count=3;
        } else {
            pending[0]=static_cast<unsigned char>(0xf0|(cp>>18));
            pending[1]=static_cast<unsigned char>(0x80|((cp>>12)&63));
            pending[2]=static_cast<unsigned char>(0x80|((cp>>6)&63));
            pending[3]=static_cast<unsigned char>(0x80|(cp&63));count=4;
        }
        out=pending[used++];return true;
    }
    bool next(unsigned char& out) noexcept {
        if(!okay||closed)return false;
        if(used<count){out=pending[used++];return true;}
        if(pos==limit)return fail();
        const auto c=static_cast<unsigned char>(input[pos++]);
        if(c=='"'){closed=true;return false;}
        if(c=='\\') {
            if(pos==limit)return fail();
            const auto escaped=static_cast<unsigned char>(input[pos++]);
            switch(escaped) {
            case '"':case '\\':case '/':out=escaped;return true;
            case 'b':out=8;return true;case 'f':out=12;return true;
            case 'n':out=10;return true;case 'r':out=13;return true;case 't':out=9;return true;
            case 'u':{
                std::uint32_t cp=0;
                if(!hex4(cp))return false;
                if(cp>=0xd800&&cp<=0xdbff) {
                    if(limit-pos<2||input[pos]!='\\'||input[pos+1]!='u')return fail();
                    pos+=2;std::uint32_t low=0;
                    if(!hex4(low)||low<0xdc00||low>0xdfff)return fail();
                    cp=0x10000+((cp-0xd800)<<10)+(low-0xdc00);
                }
                return emit(cp,out);
            }
            default:return fail();
            }
        }
        if(c<0x20)return fail();
        if(c<0x80){out=c;return true;}
        std::uint32_t cp=0,minimum=0;unsigned tail=0;
        if(c>=0xc2&&c<=0xdf){cp=c&31;minimum=0x80;tail=1;}
        else if(c>=0xe0&&c<=0xef){cp=c&15;minimum=0x800;tail=2;}
        else if(c>=0xf0&&c<=0xf4){cp=c&7;minimum=0x10000;tail=3;}
        else return fail();
        if(limit-pos<tail)return fail();
        for(unsigned i=0;i<tail;++i){
            const auto next_byte=static_cast<unsigned char>(input[pos++]);
            if((next_byte&0xc0)!=0x80)return fail();
            cp=(cp<<6)|(next_byte&63);
        }
        if(cp<minimum)return fail();
        return emit(cp,out);
    }
};
}

void Document::clear_storage() noexcept {
    root_=missing;source_=std::string_view{};position_=0;
    entries_=std::vector<Entry>{};
    children_=std::vector<Node>{};
    keys_=std::vector<Node>{};
}
Node Document::reject(Error error) noexcept {
    if(error_==Error::none)error_=error;
    return missing;
}
void Document::whitespace() noexcept {
    while(position_<source_.size()){
        const char c=source_[position_];
        if(c!=' '&&c!='\t'&&c!='\r'&&c!='\n')break;
        ++position_;
    }
}
Node Document::token(Kind k,Node parent,Node key) {
    if(entries_.size()==max_tokens)return reject(Error::token_limit);
    const auto id=static_cast<Node>(entries_.size());
    entries_.push_back(Entry{static_cast<Node>(position_),0,parent,key,0,0,0,k,0});
    ++stats_.tokens;
    return id;
}
Node Document::quoted(Node parent,Node key) {
    const auto id=token(Kind::string,parent,key);
    if(id==missing)return missing;
    Decoder d{source_,position_+1,source_.size()};
    std::uint64_t hash=hash_start;Node bytes=0;unsigned char c=0;
    while(d.next(c)){hash=(hash^c)*hash_prime;++bytes;}
    if(!d.okay||!d.closed)return reject(Error::syntax);
    position_=d.pos;
    entries_[id].end=static_cast<Node>(position_);
    entries_[id].decoded_bytes=bytes;entries_[id].decoded_hash=hash;
    return id;
}
Node Document::literal(Node parent,Node key,Kind k,const char* word) {
    const auto id=token(k,parent,key);if(id==missing)return missing;
    for(std::size_t i=0;word[i];++i) {
        if(position_==source_.size()||source_[position_++]!=word[i])return reject(Error::syntax);
    }
    entries_[id].end=static_cast<Node>(position_);
    return id;
}
Node Document::number(Node parent,Node key) {
    const auto id=token(Kind::number,parent,key);if(id==missing)return missing;
    const auto digits=[&]() {
        const auto first=position_;
        while(position_<source_.size()&&digit(static_cast<unsigned char>(source_[position_])))++position_;
        return position_!=first;
    };
    if(source_[position_]=='-')++position_;
    if(position_==source_.size())return reject(Error::syntax);
    if(source_[position_]=='0') {
        ++position_;
        if(position_<source_.size()&&digit(static_cast<unsigned char>(source_[position_])))return reject(Error::syntax);
    } else if(!digits())return reject(Error::syntax);
    if(position_<source_.size()&&source_[position_]=='.') {
        ++position_;if(!digits())return reject(Error::syntax);
    }
    if(position_<source_.size()&&(source_[position_]=='e'||source_[position_]=='E')) {
        ++position_;
        if(position_<source_.size()&&(source_[position_]=='+'||source_[position_]=='-'))++position_;
        if(!digits())return reject(Error::syntax);
    }
    entries_[id].end=static_cast<Node>(position_);
    return id;
}
Node Document::value(Node parent,Node key,std::size_t depth) {
    whitespace();if(position_==source_.size())return reject(Error::syntax);
    const char c=source_[position_];
    switch(c) {
    case '{':return container(parent,key,depth,true);
    case '[':return container(parent,key,depth,false);
    case '"':return quoted(parent,key);
    case 't':return literal(parent,key,Kind::boolean,"true");
    case 'f':return literal(parent,key,Kind::boolean,"false");
    case 'n':return literal(parent,key,Kind::null_value,"null");
    default:
        if(c=='-'||digit(static_cast<unsigned char>(c)))return number(parent,key);
        return reject(Error::syntax);
    }
}
Node Document::container(Node parent,Node key,std::size_t depth,bool object) {
    if(depth>=max_depth)return reject(Error::depth_limit);
    ++depth;if(stats_.max_depth<depth)stats_.max_depth=depth;
    const auto id=token(object?Kind::object:Kind::array,parent,key);
    if(id==missing)return missing;
    ++position_;whitespace();
    const char close=object?'}':']';
    if(position_<source_.size()&&source_[position_]==close){
        entries_[id].end=static_cast<Node>(++position_);return id;
    }
    for(;;) {
        Node member=missing;
        if(object) {
            if(position_==source_.size()||source_[position_]!='"')return reject(Error::syntax);
            member=quoted(missing,missing);if(member==missing)return missing;
            whitespace();
            if(position_==source_.size()||source_[position_++]!=':')return reject(Error::syntax);
        }
        if(value(id,member,depth)==missing)return missing;
        ++entries_[id].children_count;
        if(object)++stats_.object_members;
        whitespace();
        if(position_==source_.size())return reject(Error::syntax);
        const char c=source_[position_++];
        if(c==close){entries_[id].end=static_cast<Node>(position_);return id;}
        if(c!=',')return reject(Error::syntax);
        whitespace();
    }
}
bool Document::same_key(Node a,Node b) const noexcept {
    const auto& x=entries_[a];const auto& y=entries_[b];
    if(x.decoded_bytes!=y.decoded_bytes||x.decoded_hash!=y.decoded_hash)return false;
    Decoder left{source_,x.begin+1,x.end},right{source_,y.begin+1,y.end};
    unsigned char l=0,r=0;
    while(left.next(l))if(!right.next(r)||l!=r)return false;
    return !right.next(r)&&left.okay&&right.okay&&left.closed&&right.closed;
}
bool Document::index() {
    // One contiguous child slice per aggregate; values are in original
    // source order. Object key tokens are distinct from value children.
    Node total=0;
    for(std::size_t i=0;i<entries_.size();++i) {
        auto& e=entries_[i];e.children_begin=total;
        total+=e.children_count;e.children_count=0;
    }
    children_.resize(total);
    for(std::size_t i=0;i<entries_.size();++i) {
        const auto parent=entries_[i].parent;
        if(parent==missing)continue;
        auto& e=entries_[parent];
        children_[e.children_begin+e.children_count++]=static_cast<Node>(i);
    }
    stats_.indexed_children=total;
    if(!stats_.object_members)return true;
    // Load <=1/2, power-of-two table, exact decoded key comparison even
    // on hash collision. Probe bound is a resource refusal, not equality.
    std::size_t capacity=2;
    while(capacity<2*stats_.object_members)capacity*=2;
    keys_.assign(capacity,missing);
    const auto mask=capacity-1;
    for(std::size_t i=0;i<entries_.size();++i) {
        const auto& e=entries_[i];
        if(e.key==missing)continue;
        const auto hash=entries_[e.key].decoded_hash;
        auto slot=key_slot(hash,e.parent,mask);bool placed=false;
        for(std::size_t probe=0;probe<max_key_probes;++probe) {
            ++stats_.key_probes;
            const auto other=keys_[slot];
            if(other==missing){keys_[slot]=static_cast<Node>(i);placed=true;break;}
            const auto& old=entries_[other];
            if(old.parent==e.parent&&same_key(old.key,e.key)){reject(Error::duplicate_key);return false;}
            slot=(slot+1)&mask;
        }
        if(!placed){reject(Error::probe_limit);return false;}
    }
    return true;
}
bool Document::parse(std::string_view source) {
    clear_storage();error_=Error::none;stats_=Stats{};stats_.input_bytes=source.size();
    if(source.size()>max_bytes){reject(Error::size_limit);return false;}
    source_=source;
    try {
        const auto parsed=value(missing,missing,0);
        whitespace();
        if(parsed!=missing&&position_==source_.size()&&index()){root_=parsed;return true;}
        if(error_==Error::none)reject(Error::syntax);
    } catch(const std::bad_alloc&) {reject(Error::allocation);}
    clear_storage();return false;
}
Kind Document::kind(Node node) const noexcept {return has(node)?entries_[node].kind:Kind::invalid;}
std::size_t Document::size(Node node) const noexcept {return has(node)?entries_[node].children_count:0;}
Node Document::child(Node node,std::size_t index) const noexcept {
    if(!has(node)||index>=entries_[node].children_count)return missing;
    return children_[entries_[node].children_begin+index];
}
std::string_view Document::raw(Node node) const noexcept {
    if(!has(node))return {};
    const auto& e=entries_[node];
    return std::string_view(source_.data()+e.begin,e.end-e.begin);
}
bool Document::text_is(Node node,std::string_view expected) const noexcept {
    // Also used by the post-parse object lookup; only valid public nodes.
    if(kind(node)!=Kind::string||entries_[node].decoded_bytes!=expected.size())return false;
    const auto& e=entries_[node];Decoder d{source_,e.begin+1,e.end};
    unsigned char c=0;std::size_t offset=0;
    while(d.next(c)){
        if(offset==expected.size()||static_cast<unsigned char>(expected[offset++])!=c)return false;
    }
    return d.okay&&d.closed&&offset==expected.size();
}
Node Document::field(Node object,std::string_view key) const noexcept {
    if(kind(object)!=Kind::object||keys_.empty()||key.size()>source_.size())return missing;
    const auto hash=hash_bytes(key);const auto mask=keys_.size()-1;
    auto slot=key_slot(hash,object,mask);
    for(std::size_t probe=0;probe<max_key_probes;++probe) {
        const auto id=keys_[slot];if(id==missing)return missing;
        const auto& e=entries_[id];
        if(e.parent==object&&entries_[e.key].decoded_hash==hash&&text_is(e.key,key))return id;
        slot=(slot+1)&mask;
    }
    return missing;
}
bool Document::string(Node node,std::string& out) const {
    if(kind(node)!=Kind::string)return false;
    const auto& e=entries_[node];Decoder d{source_,e.begin+1,e.end};unsigned char c=0;
    try {
        std::string decoded;decoded.reserve(e.decoded_bytes);
        while(d.next(c))decoded.push_back(static_cast<char>(c));
        if(!d.okay||!d.closed)return false;
        out=std::move(decoded);return true;
    } catch(const std::bad_alloc&){return false;}
}
bool Document::unsigned_integer(Node node,std::uint64_t& out) const noexcept {
    if(kind(node)!=Kind::number)return false;
    const auto bytes=raw(node);std::uint64_t value=0;
    constexpr std::uint64_t maximum=~std::uint64_t{0};
    for(std::size_t i=0;i<bytes.size();++i){
        const auto c=static_cast<unsigned char>(bytes[i]);
        if(!digit(c))return false;
        const auto n=static_cast<std::uint64_t>(c-'0');
        if(value>(maximum-n)/10)return false;
        value=value*10+n;
    }
    out=value;return true;
}
bool Document::boolean(Node node,bool& out) const noexcept {
    if(kind(node)!=Kind::boolean)return false;
    out=source_[entries_[node].begin]=='t';return true;
}
} // namespace cx::formal_json
