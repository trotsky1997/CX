// SPDX-License-Identifier: Apache-2.0
#include "../src/cli_destination.hpp"
using D=cx::cli::CliDestination;
unsigned mask(const D& d) {
    unsigned result=0;
    if(d.as_bool())result|=1;
    if(d.as_text())result|=2;
    if(d.as_texts())result|=4;
    if(d.as_int())result|=8;
    if(d.as_uint())result|=16;
    if(d.as_uint64())result|=32;
    if(d.as_real())result|=64;
    if(d.as_path())result|=128;
    return result;
}
int main(){
    bool flag=false;std::string text;std::vector<std::string> texts;
    int i=0;unsigned int u=0;std::uint64_t big=0;double real=0;std::filesystem::path path;
    D none, b(flag),s(text),ss(texts),n(i),un(u),wide(big),r(real),p(path);
    if(sizeof(D)!=16||none.kind()!=D::Kind::none||mask(none)!=0)return 1;
    if(mask(b)!=1||b.kind()!=D::Kind::boolean||b.as_bool()!=&flag)return 2;
    if(mask(s)!=2||s.kind()!=D::Kind::text||s.as_text()!=&text)return 3;
    if(mask(ss)!=4||ss.kind()!=D::Kind::texts||ss.as_texts()!=&texts)return 4;
    if(mask(n)!=8||n.kind()!=D::Kind::signed_int||n.as_int()!=&i)return 5;
    if(mask(un)!=16||un.kind()!=D::Kind::unsigned_int||un.as_uint()!=&u)return 6;
    if(mask(wide)!=32||wide.kind()!=D::Kind::unsigned64||wide.as_uint64()!=&big)return 7;
    if(mask(r)!=64||r.kind()!=D::Kind::real||r.as_real()!=&real)return 8;
    if(mask(p)!=128||p.kind()!=D::Kind::path||p.as_path()!=&path)return 9;
    *b.as_bool()=true;*n.as_int()=-19;*un.as_uint()=28;*wide.as_uint64()=4294967297ull;*r.as_real()=1.25;
    *s.as_text()="text";ss.as_texts()->push_back(text);*p.as_path()=std::filesystem::path("some/path");
    if(!flag||i!=-19||u!=28||big!=4294967297ull||real!=1.25||text!="text"||texts.size()!=1||texts[0]!="text"||path.native()!="some/path")return 10;
    D copied=s;D changed;changed=p;
    if(mask(copied)!=2||copied.as_text()!=&text||mask(changed)!=128||changed.as_path()!=&path)return 11;
    changed=none;if(mask(changed)||changed.kind()!=D::Kind::none)return 12;
    return 42;
}
