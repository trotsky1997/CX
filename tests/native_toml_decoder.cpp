// SPDX-License-Identifier: Apache-2.0
// Test-only Native typed projection for official toml-test. No parser fallback.
#include "native_toml_parser.hpp"
#include <cstdio>
#include <new>
#include <string>

using namespace cx::toml_native;
namespace {
constexpr std::size_t max_output = 128u * 1024u * 1024u;
constexpr char hex[] = "0123456789abcdef";

// Error path must work without allocating, including actual bad_alloc.
// The schema is fixed; ten unsigned fields (at most20 decimal digits)
// fit within512 bytes with the constant property names. All appends
// still check the remaining physical capacity before writing.
class DiagnosticBytes {
    char bytes_[512];
    std::size_t used_=0;
public:
    bool append(std::string_view s) noexcept {
        if (s.size()>sizeof bytes_-used_) return false;
        for (std::size_t i=0;i<s.size();++i) bytes_[used_++]=s[i];
        return true;
    }
    bool number(std::uint64_t n) noexcept {
        char digits[20];
        std::size_t at=sizeof digits;
        do {
            digits[--at]=static_cast<char>('0'+n%10);
            n/=10;
        } while (n);
        return append(std::string_view(digits+at,sizeof digits-at));
    }
    bool publish() const {
        return std::fwrite(bytes_,1,used_,stderr)==used_ && std::fflush(stderr)==0;
    }
};

int failure(int rc, const ParseDiagnostic& d) {
    const char* status = rc==2 ? "invalid" : rc==3 ? "unsupported" : rc==4 ? "resource" : "transport";
    DiagnosticBytes out;
    if (!out.append("{\"schema\":\"cx.native-toml-decode-error.v1\",\"status\":\"") ||
        !out.append(status) || !out.append("\",\"code\":") || !out.number(static_cast<unsigned>(d.code)) ||
        !out.append(",\"byte\":") || !out.number(d.point.byte) ||
        !out.append(",\"line\":") || !out.number(d.point.line) ||
        !out.append(",\"column\":") || !out.number(d.point.column) ||
        !out.append(",\"scalar\":") || !out.number(static_cast<unsigned>(d.scalar)) ||
        !out.append(",\"lexical\":") || !out.number(static_cast<unsigned>(d.lexical)) ||
        !out.append(",\"hasRelated\":") || !out.append(d.has_related?"true":"false") ||
        !out.append(",\"relatedByte\":") || !out.number(d.related.byte) ||
        !out.append(",\"relatedLine\":") || !out.number(d.related.line) ||
        !out.append(",\"relatedColumn\":") || !out.number(d.related.column) ||
        !out.append("}\n") || !out.publish()) return 5;
    return rc;
}
int resource() {
    ParseDiagnostic d;d.code=ParseError::resource_limit;
    return failure(4,d);
}
int transport() {
    ParseDiagnostic d;
    return failure(5,d);
}

class Writer {
    std::string bytes_;
    bool capped_ = false;
public:
    bool capped() const noexcept { return capped_; }
    const std::string& bytes() const noexcept { return bytes_; }
    bool add(std::string_view s) {
        if (s.size() > max_output - bytes_.size()) { capped_=true; return false; }
        if (!s.empty()) bytes_.append(s.data(),s.size());
        return true;
    }
    bool ch(char c) { return add(std::string_view(&c,1)); }
    bool quoted(std::string_view s) {
        if (!ch('"')) return false;
        std::size_t from=0;
        for (std::size_t i=0;i<s.size();++i) {
            const auto c=static_cast<unsigned char>(s[i]);
            if (c>=0x20 && c!='"' && c!='\\') continue;
            if (!add(s.substr(from,i-from))) return false;
            if (c=='"' || c=='\\') {
                if (!ch('\\') || !ch(static_cast<char>(c))) return false;
            } else {
                const char escape[]={'\\','u','0','0',hex[c>>4],hex[c&15]};
                if (!add(std::string_view(escape,sizeof escape))) return false;
            }
            from=i+1;
        }
        return add(s.substr(from)) && ch('"');
    }
    bool tag_begin(std::string_view type) {
        return add("{\"type\":") && quoted(type) && add(",\"value\":");
    }
    bool tag(std::string_view type,std::string_view value) {
        return tag_begin(type) && quoted(value) && ch('}');
    }
    bool integer(std::int64_t n) {
        char digits[21];
        std::size_t at=sizeof digits;
        auto magnitude=static_cast<std::uint64_t>(n);
        if (n<0) magnitude=std::uint64_t{0}-magnitude;
        do {
            digits[--at]=static_cast<char>('0'+magnitude%10);
            magnitude/=10;
        } while (magnitude);
        if (n<0) digits[--at]='-';
        return tag("integer",std::string_view(digits+at,sizeof digits-at));
    }
    bool floating(double value) {
        static_assert(sizeof(double)==8 && __DBL_MANT_DIG__==53);
        std::uint64_t bits=0;
        __builtin_memcpy(&bits,&value,sizeof bits);
        char digits[16];
        for (unsigned i=0;i<16;++i) digits[i]=hex[(bits>>(4*(15-i)))&15];
        return tag("float-bits",std::string_view(digits,sizeof digits));
    }
};

bool write_node(Writer& out,const Tree& tree,NodeId id,std::string_view source,std::size_t depth,const ParseLimits& limits) {
    if (id>=tree.node_count() || depth>limits.max_depth) return false;
    const auto& n=tree.node(id);
    if (n.kind==NodeKind::table || n.kind==NodeKind::array) {
        const bool table=n.kind==NodeKind::table;
        if (!out.ch(table?'{':'[')) return false;
        auto entry=n.first_child;
        for (std::size_t i=0;i<n.child_count;++i) {
            if (entry>=tree.entry_count()) return false;
            const auto& e=tree.entry(entry);
            if (e.parent!=id || e.keyed!=table || e.value>=tree.node_count() ||
                tree.node(e.value).parent!=id) return false;
            if (i && !out.ch(',')) return false;
            if (table && (!out.quoted(std::string_view(e.key.data(),e.key.size())) || !out.ch(':'))) return false;
            if (!write_node(out,tree,e.value,source,depth+1,limits)) return false;
            if (i+1==n.child_count && entry!=n.last_child) return false;
            entry=e.next;
        }
        if (entry!=no_node || (!n.child_count && n.last_child!=no_node)) return false;
        return out.ch(table?'}':']');
    }
    if (n.child_count || n.first_child!=no_node || n.last_child!=no_node) return false;
    if (n.kind==NodeKind::string)
        return out.tag("string",std::string_view(n.text.data(),n.text.size()));
    if (n.scalar.status!=ScalarStatus::valid) return false;
    if (n.kind==NodeKind::integer)
        return n.scalar.kind==ScalarKind::integer && out.integer(n.scalar.integer);
    if (n.kind==NodeKind::floating)
        return n.scalar.kind==ScalarKind::floating && out.floating(n.scalar.floating);
    if (n.kind==NodeKind::boolean)
        return n.scalar.kind==ScalarKind::boolean && out.tag("bool",n.scalar.boolean?"true":"false");
    const char* type=nullptr;
    if (n.kind==NodeKind::offset_date_time && n.scalar.kind==ScalarKind::offset_date_time) type="datetime";
    if (n.kind==NodeKind::local_date_time && n.scalar.kind==ScalarKind::local_date_time) type="datetime-local";
    if (n.kind==NodeKind::local_date && n.scalar.kind==ScalarKind::local_date) type="date-local";
    if (n.kind==NodeKind::local_time && n.scalar.kind==ScalarKind::local_time) type="time-local";
    if (!type || n.span.begin.byte>n.span.end.byte || n.span.end.byte>source.size()) return false;
    // Only the validated date/time spelling is projected as a span. Integer
    // and floating tags above never echo lexical input.
    return out.tag(type,source.substr(n.span.begin.byte,n.span.end.byte-n.span.begin.byte));
}

int decode() {
    ParseLimits limits;
    std::string input;
    char chunk[8192];
    for (;;) {
        const auto n=std::fread(chunk,1,sizeof chunk,stdin);
        if (n>limits.max_bytes-input.size()) return resource();
        if (n) input.append(chunk,n);
        if (std::ferror(stdin)) return transport();
        if (std::feof(stdin)) break;
        if (!n) return transport();
    }
    Tree tree(limits);ParseDiagnostic diagnostic;
    const std::string_view source(input.data(),input.size());
    if (!parse_document(source,tree,diagnostic,limits)) {
        if (diagnostic.code==ParseError::none) return transport();
        return failure(diagnostic.code==ParseError::unsupported_scalar?3:
                       diagnostic.code==ParseError::resource_limit?4:2,diagnostic);
    }
    if (!tree.node_count() || tree.node(0).kind!=NodeKind::table || tree.node(0).parent!=no_node) return transport();
    Writer output;
    if (!write_node(output,tree,0,source,0,limits) || !output.ch('\n'))
        return output.capped()?resource():transport();
    const auto& bytes=output.bytes();
    if (std::fwrite(bytes.data(),1,bytes.size(),stdout)!=bytes.size() || std::fflush(stdout)!=0)
        return transport();
    return 0;
}
}
int main() {
    try { return decode(); }
    catch (const std::bad_alloc&) { return resource(); }
}
