#include "linear.hpp"
#include <algorithm>
#include <limits>
#include <utility>

namespace cx {
namespace {
using namespace linear_regex_detail;
struct Patch { std::uint32_t state; bool alternate; };
struct Frag { std::uint32_t start; std::vector<Patch> outs; };

class Compiler {
    std::string_view s;
    LinearRegexOptions opt;
    Program p;
    std::size_t pos = 0, depth = 0;
    std::optional<LinearRegexError> err;

    void fail(LinearRegexErrorCode c, std::size_t at) {
        if (!err) err = LinearRegexError{c, at};
    }
    std::uint32_t emit(Instruction i, std::size_t at) {
        if (err) return none;
        if (p.instructions.size() >= opt.max_states || p.instructions.size() >= none) {
            fail(LinearRegexErrorCode::state_limit, at);
            return none;
        }
        p.instructions.push_back(i);
        return static_cast<std::uint32_t>(p.instructions.size() - 1);
    }
    void patch(const std::vector<Patch>& xs, std::uint32_t target) {
        for (auto x : xs) if (x.state != none) {
            auto& i = p.instructions[x.state];
            (x.alternate ? i.alternate : i.next) = target;
        }
    }
    static void append(std::vector<Patch>& a, const std::vector<Patch>& b) {
        a.insert(a.end(), b.begin(), b.end());
    }
    void join(Frag& a, Frag b) {
        patch(a.outs, b.start);
        a.outs = std::move(b.outs);
    }
    Frag epsilon(std::size_t at) {
        auto n = emit(Instruction{Op::jump}, at);
        return {n, {{n, false}}};
    }
    Frag byte(std::array<std::uint64_t,4> bits, std::size_t at) {
        Instruction i; i.op = Op::byte_set; i.bytes = bits;
        auto n = emit(i, at); return {n, {{n, false}}};
    }
    static void set(std::array<std::uint64_t,4>& b, unsigned c) {
        b[c / 64] |= std::uint64_t(1) << (c % 64);
    }
    static bool has(const std::array<std::uint64_t,4>& b, unsigned c) {
        return (b[c / 64] >> (c % 64)) & 1;
    }
    void fold(std::array<std::uint64_t,4>& b) {
        if (!opt.ignore_case) return;
        for (unsigned c = 'A'; c <= 'Z'; ++c) if (has(b,c) || has(b,c+32)) {
            set(b,c); set(b,c+32);
        }
    }
    bool escaped(std::array<std::uint64_t,4>& b, bool in_class, unsigned& value) {
        // The caller consumed the backslash, both inside and outside a class.
        const auto at = pos - 1;
        if (pos == s.size()) { fail(LinearRegexErrorCode::invalid_pattern, at); return false; }
        unsigned c = static_cast<unsigned char>(s[pos++]);
        if ((c >= '1' && c <= '9') || c == 'k' || c == 'g') {
            fail(LinearRegexErrorCode::unsupported, at); return false;
        }
        switch (c) {
        case 'n': value='\n'; break; case 'r': value='\r'; break; case 't': value='\t'; break;
        case 'f': value='\f'; break; case 'v': value='\v'; break;
        case 'd': case 'D': case 'w': case 'W': case 's': case 'S': {
            if (in_class) { fail(LinearRegexErrorCode::unsupported, at); return false; }
            bool neg = c=='D'||c=='W'||c=='S'; char k = static_cast<char>(c | 32);
            for (unsigned x=0; x<256; ++x) {
                bool yes = k=='d' ? x>='0'&&x<='9' : k=='w' ?
                    (x>='0'&&x<='9')||(x>='A'&&x<='Z')||(x>='a'&&x<='z')||x=='_' :
                    x==' '||x=='\t'||x=='\n'||x=='\r'||x=='\f'||x=='\v';
                if (yes != neg) set(b,x);
            }
            value=256; return true;
        }
        default: value=c; break;
        }
        return true;
    }
    Frag atom() {
        auto at = pos;
        if (pos >= s.size()) { fail(LinearRegexErrorCode::invalid_pattern, pos); return {none,{}}; }
        unsigned char c = static_cast<unsigned char>(s[pos++]);
        if (c == '(') {
            if (pos < s.size() && s[pos] == '?') {
                fail(LinearRegexErrorCode::unsupported, at); return {none,{}};
            }
            if (++depth > 128) { fail(LinearRegexErrorCode::pattern_limit, at); return {none,{}}; }
            auto f = alt(); --depth;
            if (pos >= s.size() || s[pos] != ')') fail(LinearRegexErrorCode::invalid_pattern, pos);
            else ++pos;
            return f;
        }
        if (c == ')' || c=='|' || c=='*' || c=='+' || c=='?' || c=='{' || c=='}') {
            fail(LinearRegexErrorCode::invalid_pattern, at); return {none,{}};
        }
        if (c == '^'||c=='$') {
            Instruction i; i.op=c=='^'?Op::begin:Op::end;
            auto n=emit(i,at); return {n,{{n,false}}};
        }
        if (c == '.') {
            std::array<std::uint64_t,4> b; b.fill(~std::uint64_t(0));
            if (!opt.dot_matches_newline) {
                b['\n'/64] &= ~(std::uint64_t(1)<<('\n'%64));
                b['\r'/64] &= ~(std::uint64_t(1)<<('\r'%64));
            }
            return byte(b,at);
        }
        if (c == '[') return klass(at);
        std::array<std::uint64_t,4> b{}; unsigned v=c;
        if (c=='\\') {
            if (!escaped(b,false,v)) return {none,{}};
            if (v==256) { fold(b); return byte(b,at); }
        }
        set(b,v); fold(b); return byte(b,at);
    }
    Frag klass(std::size_t at) {
        bool neg=false; if (pos<s.size()&&s[pos]=='^') { neg=true; ++pos; }
        std::array<std::uint64_t,4> b{}; bool any=false, closed=false;
        if (pos<s.size()&&s[pos]==']') { set(b,']'); ++pos; any=true; }
        while (pos<s.size()) {
            if (s[pos]==']') { ++pos; closed=true; break; }
            unsigned lo=static_cast<unsigned char>(s[pos++]), hi=lo;
            if (lo=='\\') {
                unsigned v=0; if (!escaped(b,true,v)) return {none,{}}; lo=hi=v;
            }
            if (pos<s.size()&&s[pos]=='-'&&pos+1<s.size()&&s[pos+1]!=']') {
                ++pos; hi=static_cast<unsigned char>(s[pos++]);
                if (hi=='\\') {
                    unsigned v=0; if (!escaped(b,true,v)) return {none,{}}; hi=v;
                }
                if (hi<lo) { fail(LinearRegexErrorCode::invalid_range,pos-1); return {none,{}}; }
            }
            for (unsigned x=lo;x<=hi;++x) set(b,x);
            any=true;
        }
        if (!closed) fail(LinearRegexErrorCode::invalid_pattern, pos);
        if (!any) fail(LinearRegexErrorCode::invalid_pattern,at);
        if (neg) for (auto& x:b) x=~x;
        fold(b); return byte(b,at);
    }
    static bool digit(char c) { return c >= '0' && c <= '9'; }
    bool number(std::size_t& n) {
        if (pos == s.size() || !digit(s[pos])) {
            fail(LinearRegexErrorCode::invalid_pattern, pos); return false;
        }
        n = 0;
        while (pos < s.size() && digit(s[pos])) {
            auto d = static_cast<std::size_t>(s[pos] - '0');
            if (n > (std::numeric_limits<std::size_t>::max() - d) / 10) {
                fail(LinearRegexErrorCode::invalid_pattern, pos); return false;
            }
            n = n * 10 + d; ++pos;
        }
        return true;
    }
    // Copy a closed fragment before its dangling exits are patched to other fragments.
    Frag copy_fragment(std::size_t base, std::size_t count, const Frag& original,
                       std::size_t at) {
        const auto limit = std::min(opt.max_states, static_cast<std::size_t>(none));
        if (p.instructions.size() > limit || count > limit - p.instructions.size()) {
            fail(LinearRegexErrorCode::state_limit, at); return {none,{}};
        }
        auto dest = p.instructions.size();
        auto relocate = [base, dest](std::uint32_t id) -> std::uint32_t {
            return id == none ? none : static_cast<std::uint32_t>(dest + (id - base));
        };
        // Index by value because emitting can reallocate the instruction vector.
        for (std::size_t i=0; i<count; ++i) {
            auto ins = p.instructions[base+i];
            ins.next = relocate(ins.next);
            ins.alternate = relocate(ins.alternate);
            emit(ins, at);
        }
        Frag result{relocate(original.start), {}};
        for (auto x : original.outs) result.outs.push_back({relocate(x.state), x.alternate});
        return result;
    }
    Frag optional(Frag f, std::size_t at, bool loop, bool plus = false) {
        Instruction i; i.op=Op::split; i.next=f.start;
        auto n=emit(i,at);
        if (err) return {none,{}};
        if (loop) {
            patch(f.outs,n);
            return {plus ? f.start : n, {{n,true}}};
        }
        f.start=n; f.outs.push_back({n,true}); return f;
    }
    Frag repeat() {
        auto base = p.instructions.size();
        auto f=atom();
        if (err) return {none,{}};
        if (pos == s.size()) return f;
        auto at = pos;
        char q = s[pos];
        if (q=='*' || q=='+' || q=='?') {
            ++pos;
            f = optional(std::move(f), at, q!='?', q=='+');
        } else if (q=='{') {
            ++pos;
            std::size_t lower=0, upper=0;
            bool unbounded=false;
            if (!number(lower)) return {none,{}};
            upper=lower;
            if (pos < s.size() && s[pos]==',') {
                ++pos;
                if (pos < s.size() && s[pos]=='}') unbounded=true;
                else {
                    auto upper_at=pos;
                    if (!number(upper)) return {none,{}};
                    if (upper < lower) {
                        fail(LinearRegexErrorCode::invalid_range, upper_at); return {none,{}};
                    }
                }
            }
            if (pos == s.size() || s[pos]!='}') {
                fail(LinearRegexErrorCode::invalid_pattern, pos); return {none,{}};
            }
            ++pos;
            auto count=p.instructions.size()-base;
            const Frag original=f;
            if (!unbounded && upper==0) {
                p.instructions.resize(base);
                f=epsilon(at);
            } else if (unbounded && lower==0) {
                f=optional(std::move(f),at,true);
            } else {
                // The first copy is already present. Further copies use the original
                // unpatched instruction range, whose exits remain in original.outs.
                auto total = unbounded ? lower : upper;
                // Copy all required fragments before linking any of their exits.
                // The remaining copies each require at least count instructions.
                auto limit=std::min(opt.max_states, static_cast<std::size_t>(none));
                if (total-1 > (limit-p.instructions.size()) / count) {
                    fail(LinearRegexErrorCode::state_limit,at); return {none,{}};
                }
                std::vector<Frag> copies;
                copies.push_back(std::move(f));
                for (std::size_t i=1; i<total && !err; ++i)
                    copies.push_back(copy_fragment(base,count,original,at));
                if (err) return {none,{}};
                if (unbounded) {
                    // The final required copy can loop, implementing one or more.
                    copies.back()=optional(std::move(copies.back()),at,true,true);
                } else {
                    for (std::size_t i=lower; i<total && !err; ++i)
                        copies[i]=optional(std::move(copies[i]),at,false);
                }
                if (err) return {none,{}};
                f=std::move(copies[0]);
                for (std::size_t i=1; i<copies.size(); ++i) join(f,std::move(copies[i]));
            }
        } else return f;
        if (!err && pos < s.size()) {
            if (s[pos]=='?') fail(LinearRegexErrorCode::unsupported,pos);
            else if (s[pos]=='*' || s[pos]=='+' || s[pos]=='{')
                fail(LinearRegexErrorCode::invalid_pattern,pos);
        }
        return f;
    }
    Frag concat() {
        bool have=false; Frag out{none,{}};
        while(pos<s.size()&&s[pos]!=')'&&s[pos]!='|') {
            auto f=repeat();
            if (err) return {none,{}};
            if (!have) { out=std::move(f); have=true; }
            else join(out,std::move(f));
        }
        return have ? out : epsilon(pos);
    }
    Frag alt() {
        auto f=concat();
        while(!err&&pos<s.size()&&s[pos]=='|') {
            auto at=pos++; auto g=concat();
            if (err) return {none,{}};
            Instruction i; i.op=Op::split; i.next=f.start; i.alternate=g.start;
            auto n=emit(i,at); append(f.outs,g.outs); f={n,std::move(f.outs)};
        }
        return f;
    }
public:
    Compiler(std::string_view x, LinearRegexOptions o):s(x),opt(o){}
    std::expected<void,LinearRegexError> run(Program& output) {
        if(s.size()>opt.max_pattern_bytes)
            return std::unexpected(LinearRegexError{LinearRegexErrorCode::pattern_limit,opt.max_pattern_bytes});
        auto f=alt();
        if(!err&&pos!=s.size()) fail(LinearRegexErrorCode::invalid_pattern,pos);
        if(!err) {
            Instruction i; i.op=Op::accept; auto a=emit(i,pos);
            if (!err) { patch(f.outs,a); p.start=f.start; }
        }
        if(err) return std::unexpected(*err);
        output=std::move(p);
        return {};
    }
};
}
std::expected<void,LinearRegexError>
LinearRegexProgram::compile(std::string_view s, LinearRegexOptions o) {
    auto result=Compiler(s,o).run(program_);
    if(result) options_=o;
    return result;
}
#if !defined(__STDC_HOSTED__) || __STDC_HOSTED__
std::expected<LinearRegex,LinearRegexError> LinearRegex::compile(std::string_view s, LinearRegexOptions o) {
    LinearRegex pattern;
    auto result=pattern.program_.compile(s,o);
    if(!result) return std::unexpected(result.error());
    return pattern;
}
#endif
} // namespace cx
