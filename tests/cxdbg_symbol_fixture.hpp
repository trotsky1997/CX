#pragma once
#include "cxdbg_material_fixture.hpp"

namespace cx::debug::symbol_fixture {
using fixture::Image;
using fixture::number;
using fixture::put;
using fixture::text;
inline Image elf(bool unsupported_die_form=false) {
    Image abbreviations;
    for(const auto value:{1,0x11,1,3,0x0e,0,0,2,0x2e,0,3})
        number(abbreviations,static_cast<unsigned>(value),1);
    number(abbreviations,unsupported_die_form?0x77:0x0e,1);
    for(const auto value:{0x11,1,0x12,6,0x3a,0x0b,0x3b,0x0b,0,0,0})
        number(abbreviations,static_cast<unsigned>(value),1);
    Image strings; text(strings,"unit.cpp"); text(strings,"demo");
    Image body; number(body,4,2); number(body,0,4); number(body,8,1);
    number(body,1,1); number(body,0,4);
    number(body,2,1); number(body,9,4); number(body,0x401000,8); number(body,32,4);
    number(body,1,1); number(body,10,1); number(body,0,1);
    Image info; number(info,body.size(),4); info.insert(info.end(),body.begin(),body.end());
    struct Section { string name; Image data; std::uint64_t address{},flags{}; };
    std::vector<Section> sections{
        {".debug_line",fixture::dwarf(2,7)},{".text",Image(32),0x401000,6},
        {".debug_info",info},{".debug_abbrev",abbreviations},{".debug_str",strings}};
    Image names{std::byte{0}}; const auto names_name=names.size(); text(names,".shstrtab");
    std::vector<std::size_t> name_offsets;
    for(const auto& section:sections) { name_offsets.push_back(names.size()); text(names,section.name); }
    const std::size_t count=sections.size()+2,table=64,data=table+count*64;
    std::size_t total=data+names.size(); for(const auto& section:sections) total+=section.data.size();
    Image result(total);
    put(result,0,0x464c457f,4); put(result,4,2,1); put(result,5,1,1); put(result,6,1,1);
    put(result,16,2,2); put(result,18,62,2); put(result,20,1,4); put(result,40,table,8);
    put(result,52,64,2); put(result,58,64,2); put(result,60,count,2); put(result,62,1,2);
    const auto section_header=[&](std::size_t index,std::size_t name,unsigned type,std::uint64_t flags,
        std::uint64_t address,std::size_t offset,std::size_t size) {
        const auto at=table+index*64;
        put(result,at,name,4); put(result,at+4,type,4); put(result,at+8,flags,8);
        put(result,at+16,address,8); put(result,at+24,offset,8); put(result,at+32,size,8);
    };
    section_header(1,names_name,3,0,0,data,names.size());
    std::copy(names.begin(),names.end(),result.begin()+data);
    auto offset=data+names.size();
    for(std::size_t index=0;index<sections.size();++index) {
        const auto& section=sections[index];
        section_header(index+2,name_offsets[index],1,section.flags,section.address,offset,section.data.size());
        std::copy(section.data.begin(),section.data.end(),result.begin()+offset); offset+=section.data.size();
    }
    return result;
}
inline Image symbol_record(Image payload) {
    // CodeView's record length includes kind/data and trailing LF_PAD bytes.
    unsigned padding=static_cast<unsigned>((4-(payload.size()+2)%4)%4);
    for(unsigned remaining=padding;remaining;--remaining) number(payload,0xf0+remaining,1);
    Image result; number(result,payload.size(),2); result.insert(result.end(),payload.begin(),payload.end()); return result;
}
inline Image pdb(const string& source="main.cpp") {
    Image proc; number(proc,0x1110,2);
    number(proc,0,4); number(proc,0,4); number(proc,0,4);
    number(proc,32,4); number(proc,0,4); number(proc,32,4); number(proc,0x1002,4);
    number(proc,0,4); number(proc,1,2); number(proc,0,1); text(proc,"demo");
    const auto procedure=symbol_record(std::move(proc));
    Image pub; number(pub,0x110e,2); number(pub,2,4); number(pub,0,4); number(pub,1,2); text(pub,"demo");
    const auto public_symbols=symbol_record(std::move(pub));
    Image pointer; number(pointer,0x1002,2); number(pointer,0x74,4); number(pointer,0,4);
    Image arguments; number(arguments,0x1201,2); number(arguments,0,4);
    Image function; number(function,0x1008,2); number(function,0x74,4); number(function,0,1);
    number(function,0,1); number(function,0,2); number(function,0x1001,4);
    Image unknown; number(unknown,0x7777,2);
    Image records;
    for(auto record:{symbol_record(std::move(pointer)),symbol_record(std::move(arguments)),
                     symbol_record(std::move(function)),symbol_record(std::move(unknown))})
        records.insert(records.end(),record.begin(),record.end());
    Image tpi(56); put(tpi,0,20040203,4); put(tpi,4,56,4);
    put(tpi,8,0x1000,4); put(tpi,12,0x1004,4); put(tpi,16,records.size(),4);
    put(tpi,20,0xffff,2); put(tpi,22,0xffff,2);
    tpi.insert(tpi.end(),records.begin(),records.end());
    const auto lines=fixture::c13(source);
    Image module; number(module,4,4); module.insert(module.end(),procedure.begin(),procedure.end());
    module.insert(module.end(),lines.begin(),lines.end());
    Image dbi(144);
    put(dbi,0,0xffffffffu,4); put(dbi,4,19990903u,4); put(dbi,8,1,4);
    put(dbi,12,0xffff,2); put(dbi,16,0xffff,2); put(dbi,20,5,2);
    put(dbi,24,80,4); put(dbi,58,0x8664,2);
    put(dbi,64+34,4,2); put(dbi,64+36,4+procedure.size(),4);
    put(dbi,64+44,lines.size(),4); put(dbi,64+48,1,2);
    const string unit="unit",object="unit.obj";
    for(std::size_t index=0;index<unit.size();++index) dbi[128+index]=std::byte(static_cast<unsigned char>(unit[index]));
    for(std::size_t index=0;index<object.size();++index) dbi[133+index]=std::byte(static_cast<unsigned char>(object[index]));
    Image result(9*512);
    constexpr char signature[]="Microsoft C/C++ MSF 7.00\r\n\x1a" "DS\0\0\0";
    for(unsigned index=0;index<32;++index) result[index]=std::byte(static_cast<unsigned char>(signature[index]));
    put(result,32,512,4); put(result,36,1,4); put(result,40,9,4); put(result,44,44,4); put(result,52,3,4);
    put(result,3*512,4,4);
    constexpr std::size_t directory=4*512;
    put(result,directory,6,4);
    put(result,directory+4,0xffffffffu,4); put(result,directory+8,0xffffffffu,4);
    put(result,directory+12,tpi.size(),4); put(result,directory+16,dbi.size(),4);
    put(result,directory+20,module.size(),4); put(result,directory+24,public_symbols.size(),4);
    for(unsigned index=0;index<4;++index) put(result,directory+28+index*4,index+5,4);
    std::copy(tpi.begin(),tpi.end(),result.begin()+5*512);
    std::copy(dbi.begin(),dbi.end(),result.begin()+6*512);
    std::copy(module.begin(),module.end(),result.begin()+7*512);
    std::copy(public_symbols.begin(),public_symbols.end(),result.begin()+8*512);
    return result;
}
} // namespace cx::debug::symbol_fixture
