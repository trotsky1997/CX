// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "../src/cxdbg_materials.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <stdexcept>

namespace cx::debug::fixture {
using Image = std::vector<std::byte>;
inline void put(Image& image, std::size_t at, std::uint64_t value, unsigned width) {
    for (unsigned i=0; i<width; ++i) image.at(at+i) = std::byte((value >> (8*i)) & 255);
}
inline void number(Image& image, std::uint64_t value, unsigned width) {
    const auto at = image.size(); image.resize(at+width); put(image, at, value, width);
}
inline void text(Image& image, const string& value) {
    for (const auto byte : value) image.push_back(std::byte(static_cast<unsigned char>(byte)));
    image.push_back(std::byte{0});
}
inline void subsection(Image& image, std::uint32_t kind, const Image& payload) {
    number(image, kind, 4); number(image, payload.size(), 4);
    image.insert(image.end(), payload.begin(), payload.end());
    while (image.size()%4) image.push_back(std::byte{0});
}
inline Image dwarf(std::uint16_t version = 2, std::uint32_t column = 0) {
    Image prologue;
    for (unsigned value : {1,1,251,14,13,0,1,1,1,1,0,0,0,1,0,0,1,0}) number(prologue,value,1);
    text(prologue, "main.cpp");
    number(prologue,0,1); number(prologue,0,1); number(prologue,0,1); number(prologue,0,1);
    Image program;
    number(program,0,1); number(program,9,1); number(program,2,1); number(program,0x401000,8);
    if (column) { number(program,5,1); number(program,column,1); }
    number(program,1,1); // emit line 1 at 0x401000
    number(program,2,1); number(program,8,1);
    number(program,3,1); number(program,4,1);
    number(program,1,1); // emit line 5 at 0x401008
    number(program,2,1); number(program,8,1);
    number(program,0,1); number(program,1,1); number(program,1,1);
    Image result;
    number(result,2+4+prologue.size()+program.size(),4); number(result,version,2); number(result,prologue.size(),4);
    result.insert(result.end(),prologue.begin(),prologue.end());
    result.insert(result.end(),program.begin(),program.end());
    return result;
}
inline Image elf(std::uint16_t version = 2, std::uint32_t column = 0) {
    const auto line = dwarf(version,column);
    Image names{std::byte{0}};
    const auto names_name = names.size(); text(names,".shstrtab");
    const auto line_name = names.size(); text(names,".debug_line");
    const auto text_name = names.size(); text(names,".text");
    constexpr std::size_t table=64, count=4, data=table+count*64;
    const auto line_offset=data+names.size(), text_offset=line_offset+line.size();
    Image result(text_offset+32);
    put(result,0,0x464c457f,4); put(result,4,2,1); put(result,5,1,1); put(result,6,1,1);
    put(result,16,2,2); put(result,18,62,2); put(result,20,1,4); put(result,40,table,8);
    put(result,52,64,2); put(result,58,64,2); put(result,60,count,2); put(result,62,1,2);
    const auto section=[&](unsigned index,std::uint64_t name,unsigned type,std::uint64_t flags,
                           std::uint64_t address,std::uint64_t offset,std::uint64_t size) {
        const auto at=table+index*64;
        put(result,at,name,4); put(result,at+4,type,4); put(result,at+8,flags,8);
        put(result,at+16,address,8); put(result,at+24,offset,8); put(result,at+32,size,8);
    };
    section(1,names_name,3,0,0,data,names.size());
    section(2,line_name,1,0,0,line_offset,line.size());
    section(3,text_name,1,6,0x401000,text_offset,32);
    std::copy(names.begin(),names.end(),result.begin()+data);
    std::copy(line.begin(),line.end(),result.begin()+line_offset);
    return result;
}
inline Image pe(const string& embedded = "Z:\\unopened\\recorded.pdb") {
    Image result(0x800);
    put(result,0,0x5a4d,2); put(result,0x3c,0x80,4); put(result,0x80,0x4550,4);
    constexpr std::size_t coff=0x84,opt=0x98,section=opt+240;
    put(result,coff,0x8664,2); put(result,coff+2,2,2); put(result,coff+16,240,2);
    put(result,opt,0x20b,2); put(result,opt+24,0x140000000ull,8); put(result,opt+60,0x200,4);
    put(result,opt+108,16,4); put(result,opt+112+6*8,0x2000,4); put(result,opt+112+6*8+4,28,4);
    const auto sec=[&](std::size_t at,const string& name,unsigned va,unsigned raw) {
        for(std::size_t i=0;i<name.size();++i) result[at+i]=std::byte(static_cast<unsigned char>(name[i]));
        put(result,at+8,0x200,4); put(result,at+12,va,4); put(result,at+16,0x200,4); put(result,at+20,raw,4);
    };
    sec(section,".text",0x1000,0x200); sec(section+40,".rdata",0x2000,0x400);
    put(result,0x400+12,2,4); put(result,0x400+16,24+embedded.size()+1,4);
    put(result,0x400+20,0x2020,4); put(result,0x400+24,0x420,4); put(result,0x420,0x53445352,4); put(result,0x420+20,1,4);
    for(std::size_t i=0;i<embedded.size();++i) result[0x420+24+i]=std::byte(static_cast<unsigned char>(embedded[i]));
    return result;
}
inline Image c13(const string& source = "main.cpp") {
    Image strings{std::byte{0}}; text(strings,source);
    Image checksums; number(checksums,1,4); number(checksums,0,1); number(checksums,0,1); number(checksums,0,2);
    Image lines;
    number(lines,0,4); number(lines,1,2); number(lines,0,2); number(lines,16,4);
    number(lines,0,4); number(lines,2,4); number(lines,28,4);
    number(lines,0,4); number(lines,10,4); number(lines,8,4); number(lines,11,4);
    Image result;
    subsection(result,0xf3,strings); subsection(result,0xf4,checksums); subsection(result,0xf2,lines);
    return result;
}
inline Image pdb(const string& source = "main.cpp") {
    const auto lines=c13(source);
    Image module; number(module,4,4); module.insert(module.end(),lines.begin(),lines.end());
    Image dbi(144);
    put(dbi,0,0xffffffffu,4); put(dbi,4,19990903u,4); put(dbi,8,1,4);
    put(dbi,12,0xffff,2); put(dbi,16,0xffff,2); put(dbi,20,0xffff,2);
    put(dbi,24,80,4); put(dbi,58,0x8664,2);
    put(dbi,64+34,4,2); put(dbi,64+36,4,4); put(dbi,64+44,lines.size(),4); put(dbi,64+48,1,2);
    const string module_name="unit", object="unit.obj";
    for(std::size_t i=0;i<module_name.size();++i) dbi[128+i]=std::byte(static_cast<unsigned char>(module_name[i]));
    for(std::size_t i=0;i<object.size();++i) dbi[133+i]=std::byte(static_cast<unsigned char>(object[i]));
    Image result(5*512);
    constexpr char signature[]="Microsoft C/C++ MSF 7.00\r\n\x1a" "DS\0\0\0";
    for(unsigned i=0;i<32;++i) result[i]=std::byte(static_cast<unsigned char>(signature[i]));
    put(result,32,512,4); put(result,36,1,4); put(result,40,5,4); put(result,44,32,4); put(result,52,1,4);
    put(result,512,2,4); put(result,1024,5,4);
    for(unsigned i=0;i<3;++i) put(result,1028+i*4,0xffffffffu,4);
    put(result,1040,dbi.size(),4); put(result,1044,module.size(),4); put(result,1048,3,4); put(result,1052,4,4);
    std::copy(dbi.begin(),dbi.end(),result.begin()+3*512);
    std::copy(module.begin(),module.end(),result.begin()+4*512);
    return result;
}
struct Directory {
    Path root;
    Directory() {
        root=fs::temp_directory_path()/path("cxdbg-material-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        if (!fs::create_directory(root)) throw std::runtime_error("cannot create owned fixture directory");
    }
    ~Directory() { std::error_code error; fs::remove_all(root,error); }
    Path write(const char* name,const Image& bytes) const {
        const auto file=root/name;
        std::ofstream output(file,std::ios::binary);
        output.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
        if (!output) throw std::runtime_error("cannot write owned byte fixture");
        return file;
    }
};
} // namespace cx::debug::fixture
