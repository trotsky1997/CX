// SPDX-License-Identifier: Apache-2.0
// Read only actual retained producer bytes supplied by the test runner.
// Passing this parser fixture is not fresh Strict admission. Mutation
// controls are refusals only; never synthesize a positive report.
#include "../src/formal_evidence.hpp"
#include <cstdio>
using namespace cx::formal;
namespace {
bool read(const char* path,Text& out) {
    auto* f=std::fopen(path,"rb");if(!f)return false;
    char chunk[4096];bool ok=true;
    while(true) {
        const auto n=std::fread(chunk,1,sizeof(chunk),f);
        if(n>1024*1024-out.size()){ok=false;break;}
        out.append(chunk,n);
        if(n<sizeof(chunk)){ok=!std::ferror(f)&&std::feof(f);break;}
    }
    return std::fclose(f)==0&&ok;
}
bool replace_once(Text& t,const char* from,const char* to) {
    const auto p=t.find(from);if(p==Text::npos||t.find(from,p+View(from).size())!=Text::npos)return false;
    t.replace(p,View(from).size(),to);return true;
}
}
int main(int argc,char** argv) {
    // Actual accepted strict, actual unsupported strict, actual selected SDK
    // report and exact original prefix/driver/version/physical driver extent.
    if(argc!=8)return 1;
    Text positive,negative,sdk;
    if(!read(argv[1],positive)||!read(argv[2],negative)||!read(argv[3],sdk))return 2;
    SafetyEvidence s;
    if(!safety_report(view(positive),23,s)||!s.accepted||s.unsupported||s.object_bytes==0||
       !s.diagnostics.lines.empty())return 3;
    if(!safety_report(view(negative),23,s)||s.accepted||!s.unsupported||s.diagnostics.lines.empty())return 4;
    Text altered=positive;
    if(!replace_once(altered,"\"validatedABI\":true","\"validatedABI\":false")||safety_report(view(altered),23,s))return 5;
    altered=positive;
    if(!replace_once(altered,"\"unsafe\":0","\"unsafe\":1")||safety_report(view(altered),23,s))return 6;
    altered=positive;altered.pop_back();if(safety_report(view(altered),23,s))return 7;
    if(safety_report(view(positive),26,s))return 8;
    std::uint64_t bytes=0;
    for(const char* p=argv[7];*p;++p){if(*p<'0'||*p>'9'||bytes>100000000)return 9;bytes=bytes*10+static_cast<unsigned>(*p-'0');}
    if(!sdk_report(view(sdk),argv[4],argv[5],argv[6],bytes))return 10;
    // The real metadata driverBytes is read work (ELF64 header), not
    // executable extent. A physical extent under the header is invalid.
    if(sdk_report(view(sdk),argv[4],argv[5],argv[6],63))return 11;
    // Preserve actual report bytes; mutate only the measured read count.
    altered=sdk;
    if(!replace_once(altered,"\"driverBytes\":64","\"driverBytes\":63")||
       sdk_report(view(altered),argv[4],argv[5],argv[6],bytes))return 12;
    if(sdk_report(view(sdk),"/wrong-prefix",argv[5],argv[6],bytes))return 13;
    // Exact newly selected producer base count; the old and an unknown
    // count are independent refusal mutations of the actual raw work row.
    altered=sdk;
    if(!replace_once(altered,"\"headerFiles\":10,\"headerBytes\":","\"headerFiles\":8,\"headerBytes\":")||
       sdk_report(view(altered),argv[4],argv[5],argv[6],bytes))return 14;
    altered=sdk;
    if(!replace_once(altered,"\"headerFiles\":10,\"headerBytes\":","\"headerFiles\":11,\"headerBytes\":")||
       sdk_report(view(altered),argv[4],argv[5],argv[6],bytes))return 15;
    // Actual selected FS-paths v2 producer metadata (lossless compact
    // projection of retained installer discovery). These are refusals
    // only; never construct a positive or accept an old runtime scope.
    altered=sdk;
    if(!replace_once(altered,"\"scope\":\"native-counted-fs-paths-v2\"","\"scope\":\"native-counted-fs-paths-v1\"")||
       sdk_report(view(altered),argv[4],argv[5],argv[6],bytes))return 16;
    altered=sdk;
    if(!replace_once(altered,"\"archiveBytes\":18408,\"archiveMembers\":3","\"archiveBytes\":18408,\"archiveMembers\":2")||
       !replace_once(altered,"\"fsPathsArchiveMembers\":3","\"fsPathsArchiveMembers\":2")||
       sdk_report(view(altered),argv[4],argv[5],argv[6],bytes))return 17;
    altered=sdk;
    if(!replace_once(altered,"\"fsPathsArchiveMembers\":3","\"fsPathsArchiveMembers\":2")||
       sdk_report(view(altered),argv[4],argv[5],argv[6],bytes))return 18;
    return 42;
}
