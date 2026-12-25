// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_editorconfig.hpp"
#include <algorithm>
#include <cctype>
#include <limits>

namespace cx::fmt::editorconfig {
namespace {
std::string trim(std::string_view s) {
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return std::string(s.substr(a, b - a));
}
std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool parse_bool(const std::string& s, bool& out) {
    const auto v = lower(s);
    if (v == "true") { out = true; return true; }
    if (v == "false") { out = false; return true; }
    return false;
}
bool parse_uint(const std::string& s, unsigned& out) {
    if (s.empty()) return false;
    unsigned long long n = 0;
    for (unsigned char c : s) {
        if (!std::isdigit(c)) return false;
        n = n * 10 + (c - '0');
        if (n > std::numeric_limits<unsigned>::max()) return false;
    }
    if (n == 0) return false;
    out = static_cast<unsigned>(n);
    return true;
}
void assign(Properties& p, const std::string& key, const std::string& value,
            std::size_t line, std::vector<Diagnostic>& errors) {
    auto bad = [&] { errors.push_back({line, "invalid value for " + key + ": " + value}); };
    bool b; unsigned n;
    static constexpr std::string_view keys[] = {"indent_style", "indent_size", "tab_width", "end_of_line", "insert_final_newline", "trim_trailing_whitespace", "max_line_length"};
    for (unsigned i = 0; i < sizeof(keys)/sizeof(*keys); ++i) {
        if (key != keys[i]) continue;
        p.specified |= 1u << i;
        if (value == "unset") {
            if (i == 0) p.use_tabs.reset();
            if (i == 1) p.indent_size.reset();
            if (i == 2) p.tab_width.reset();
            if (i == 3) p.end_of_line.reset();
            if (i == 4) p.insert_final_newline.reset();
            if (i == 5) p.trim_trailing_whitespace.reset();
            if (i == 6) p.max_line_length.reset();
            return;
        }
        break;
    }
    if (key == "root") { if (parse_bool(value,b)) p.root=b; else bad(); }
    else if (key == "indent_style") {
        const auto v=lower(value); if (v=="tab") p.use_tabs=true; else if(v=="space") p.use_tabs=false; else bad();
    } else if (key == "indent_size") {
        if (lower(value)=="tab") p.indent_size=0; else if(parse_uint(value,n)) p.indent_size=n; else bad();
    } else if (key == "tab_width") { if(parse_uint(value,n)) p.tab_width=n; else bad(); }
    else if (key == "end_of_line") { const auto v=lower(value); if(v=="lf"||v=="crlf"||v=="cr") p.end_of_line=v; else bad(); }
    else if (key == "insert_final_newline") { if(parse_bool(value,b)) p.insert_final_newline=b; else bad(); }
    else if (key == "trim_trailing_whitespace") { if(parse_bool(value,b)) p.trim_trailing_whitespace=b; else bad(); }
    else if (key == "max_line_length") {
        if(lower(value)=="off") p.max_line_length=0; else if(parse_uint(value,n)) p.max_line_length=n; else bad();
    }
}
bool glob_match(std::string_view p, std::string_view s) {
    std::vector<unsigned char> prev(s.size()+1), next(s.size()+1); prev[0]=1;
    for (std::size_t i=0;i<p.size();) {
        std::fill(next.begin(),next.end(),0);
        if (p[i]=='*') {
            const bool doublestar = i+1<p.size() && p[i+1]=='*';
            const bool directory_globstar = doublestar && i+2<p.size() && p[i+2]=='/' &&
                (i == 0 || p[i-1]=='/');
            i += directory_globstar ? 3 : doublestar ? 2 : 1;
            next[0]=prev[0];
            if (directory_globstar) {
                // **/ matches zero or more whole directory components.
                bool reachable = prev[0] != 0;
                for (std::size_t j=1;j<=s.size();++j) {
                    next[j] = static_cast<unsigned char>(prev[j] || (reachable && s[j-1]=='/'));
                    reachable = reachable || prev[j] != 0;
                }
            } else {
                for(std::size_t j=1;j<=s.size();++j)
                    next[j]=static_cast<unsigned char>(prev[j] || (next[j-1] && (doublestar || s[j-1]!='/')));
            }
        } else if (p[i]=='?') {
            ++i; for(std::size_t j=1;j<=s.size();++j) if(s[j-1]!='/' && prev[j-1]) next[j]=1;
        } else if (p[i]=='[') {
            std::size_t close=p.find(']',i+1);
            if(close==std::string_view::npos) { ++i; for(std::size_t j=1;j<=s.size();++j) if(s[j-1]=='['&&prev[j-1]) next[j]=1; }
            else {
                bool negate=i+1<close&&(p[i+1]=='!'||p[i+1]=='^'); std::size_t a=i+(negate?2:1); i=close+1;
                for(std::size_t j=1;j<=s.size();++j) if(s[j-1]!='/') {
                    bool hit=false; for(std::size_t k=a;k<close;++k) { if(k+2<close&&p[k+1]=='-') { hit |= s[j-1]>=p[k]&&s[j-1]<=p[k+2]; k+=2; } else hit |= s[j-1]==p[k]; }
                    if((negate?!hit:hit)&&prev[j-1]) next[j]=1;
                }
            }
        } else {
            char c=p[i++]; if(c=='\\'&&i<p.size()) c=p[i++];
            for(std::size_t j=1;j<=s.size();++j) if(s[j-1]==c&&prev[j-1]) next[j]=1;
        }
        prev.swap(next);
    }
    return prev[s.size()]!=0;
}
} // namespace
void overlay(Properties& to, const Properties& from) {
    to.specified |= from.specified;
    if (from.specified & (1u << 0)) to.use_tabs = from.use_tabs;
    if (from.specified & (1u << 1)) to.indent_size = from.indent_size;
    if (from.specified & (1u << 2)) to.tab_width = from.tab_width;
    if (from.specified & (1u << 3)) to.end_of_line = from.end_of_line;
    if (from.specified & (1u << 4)) to.insert_final_newline = from.insert_final_newline;
    if (from.specified & (1u << 5)) to.trim_trailing_whitespace = from.trim_trailing_whitespace;
    if (from.specified & (1u << 6)) to.max_line_length = from.max_line_length;
}
Document parse(std::string_view text) {
    Document d; Section* current=nullptr; std::size_t line=1, pos=0;
    while(pos<=text.size()) {
        std::size_t end=text.find('\n',pos); if(end==std::string_view::npos) end=text.size();
        std::string raw(text.substr(pos,end-pos)); if(!raw.empty()&&raw.back()=='\r') raw.pop_back();
        auto s=trim(raw);
        if(!s.empty()&&s[0]!='#'&&s[0]!=';') {
            if(s.front()=='[') {
                // The enclosing section delimiter is the final bracket;
                // a glob can itself contain bracket character classes.
                auto close=s.rfind(']');
                if(close==std::string::npos||!trim(std::string_view(s).substr(close+1)).empty()||trim(std::string_view(s).substr(1,close==std::string::npos?0:close-1)).empty()) {
                    d.diagnostics.push_back({line,"malformed section header"}); current=nullptr;
                } else { d.sections.push_back({trim(std::string_view(s).substr(1,close-1)),line,{}}); current=&d.sections.back(); }
            } else {
                auto eq=s.find('='); if(eq==std::string::npos) d.diagnostics.push_back({line,"expected key=value"});
                else { auto key=lower(trim(std::string_view(s).substr(0,eq))); auto value=trim(std::string_view(s).substr(eq+1));
                    static const char* known[]={"root","indent_style","indent_size","tab_width","end_of_line","insert_final_newline","trim_trailing_whitespace","max_line_length"};
                    bool supported=false; for(auto k:known) if(key==k) supported=true;
                    if(supported) assign(current?current->properties:d.properties,key,lower(value),line,d.diagnostics);
                }
            }
        }
        if(end==text.size()) break; pos=end+1; ++line;
    }
    return d;
}
Applied apply(const Document& d, std::string_view path) {
    Applied a; a.diagnostics=d.diagnostics; a.properties=d.properties;
    std::string normalized(path); std::replace(normalized.begin(),normalized.end(),'\\','/');
    while(normalized.rfind("./",0)==0) normalized.erase(0,2);
    const std::string_view relative(normalized);
    const auto slash = relative.find_last_of('/');
    const auto basename = slash == std::string_view::npos ? relative : relative.substr(slash + 1);
    for (const auto& sec : d.sections) {
        std::string_view pattern(sec.glob);
        const bool anchored = pattern.starts_with("/");
        if (anchored) pattern.remove_prefix(1);
        const auto subject = !anchored && pattern.find('/') == std::string_view::npos ? basename : relative;
        if (glob_match(pattern, subject)) overlay(a.properties, sec.properties);
    }
    return a;
}
Applied read_apply(std::string_view text, std::string_view path) { return apply(parse(text),path); }
} // namespace cx::fmt::editorconfig
