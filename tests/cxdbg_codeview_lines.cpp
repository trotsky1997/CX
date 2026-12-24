// SPDX-License-Identifier: Apache-2.0
#include "../src/cxdbg_codeview_lines.hpp"

#include <cassert>
#include <cstdint>
#include <vector>

namespace {
void u16(std::vector<std::uint8_t>& b, std::uint16_t v) { b.push_back(v); b.push_back(v>>8); }
void u32(std::vector<std::uint8_t>& b, std::uint32_t v) { for(int i=0;i<4;++i) b.push_back(v>>(8*i)); }
void subsection(std::vector<std::uint8_t>& b, std::uint32_t kind, const std::vector<std::uint8_t>& p) {
    u32(b,kind); u32(b,static_cast<std::uint32_t>(p.size())); b.insert(b.end(),p.begin(),p.end());
    while (b.size()%4) b.push_back(0);
}
}

int main() {
    using namespace cx::debug;
    std::vector<std::uint8_t> artifact;
    subsection(artifact,0xF3,{0,'a','.','c','p','p',0});
    std::vector<std::uint8_t> files;
    u32(files,1); files.push_back(0); files.push_back(0); u16(files,0);
    subsection(artifact,0xF4,files);
    std::vector<std::uint8_t> lines;
    u32(lines,0); u16(lines,1); u16(lines,0); u32(lines,16); // contribution
    u32(lines,0); u32(lines,2); u32(lines,28); // file block
    u32(lines,0); u32(lines,0x00000001); // first line at offset 0, line 1
    u32(lines,8); u32(lines,0x00000002); // second line at offset 8, line 2
    subsection(artifact,0xF2,lines);

    const auto parsed=parse_codeview_c13_lines(artifact.data(),artifact.size());
    assert(parsed && parsed.lines.size()==2);
    assert(parsed.lines[0].source_path=="a.cpp" && parsed.lines[0].line==1);
    assert(parsed.lines[0].length==8 && parsed.lines[1].section_offset==8);
    auto converted=codeview_lines_to_records(parsed.lines,{{1,0x1000,16}},"unit");
    assert(converted && converted.records.size()==2);
    assert(converted.records[0].section_offset==0x1000 && converted.records[1].section_offset==0x1008);
    auto missing=codeview_lines_to_records(parsed.lines,{},"unit");
    assert(!missing && missing.error==CodeViewLineError::missing_section_mapping);


    std::vector<std::uint8_t> from_pdb;
    subsection(from_pdb, 0xF4, files);
    subsection(from_pdb, 0xF2, lines);
    const std::uint8_t global_names[] = {0, 'p', '.', 'c', 'p', 'p', 0};
    auto absent = parse_codeview_c13_lines(from_pdb.data(), from_pdb.size());
    assert(absent.error == CodeViewLineError::missing_string_table);
    auto named = parse_codeview_c13_lines(from_pdb.data(), from_pdb.size(), {}, global_names);
    assert(named && named.lines.size() == 2 && named.lines.front().source_path == "p.cpp");
    auto local = parse_codeview_c13_lines(artifact.data(), artifact.size(), {}, global_names);
    assert(local && local.lines.front().source_path == "a.cpp");

    const std::uint8_t short_input[]={0xF2};
    auto malformed=parse_codeview_c13_lines(short_input,sizeof(short_input));
    assert(!malformed && malformed.error==CodeViewLineError::truncated);
}
