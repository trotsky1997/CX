#include <cx/test/native_test_report.hpp>
using namespace cx;
using namespace cx::test;
ByteBuffer text(const char* value){ByteBuffer b;for(int i=0;value[i]!=0;++i)(void)b.try_append(static_cast<unsigned char>(value[i]));return b;}
bool same(const ByteBuffer& value,const char* expected){
    int i=0;while(expected[i]!=0){unsigned int byte=0;if(!value.try_read(i,byte)||byte!=static_cast<unsigned char>(expected[i]))return false;++i;}
    return value.size()==i;
}
void good(NativeTestCase& c) noexcept{(void)c.expect(true);(void)c.expect(true,text("ignored"));}
void bad(NativeTestCase& c) noexcept{
    ByteBuffer d;(void)d.try_append(65u);(void)d.try_append(34u);(void)d.try_append(92u);(void)d.try_append(10u);
    (void)d.try_append(0xf0u);(void)d.try_append(0x9fu);(void)d.try_append(0x98u);(void)d.try_append(0x80u);
    (void)d.try_append(0u);(void)d.try_append(90u);
    (void)c.expect(false,d);(void)c.expect(false,text("not_first"));
}
void empty_case(NativeTestCase&) noexcept{}
void invalid(NativeTestCase& c) noexcept{ByteBuffer d;(void)d.try_append(255u);(void)c.expect(false,d);}
void limited(NativeTestCase& c) noexcept{for(int i=0;i<65;++i)(void)c.expect(true);}
bool line(const NativeTestReportBuffer& buffer,int& offset,ModelArena& model){
    JsonWire wire;bool ended=false;
    while(offset<buffer.size()){
        unsigned int byte=0;if(!buffer.try_read(offset++,byte))return false;
        if(byte==10u){ended=true;break;}
        if(!wire.try_append(byte))return false;
    }
    JsonParseResult parsed;return ended&&parse_json(wire,model,parsed)==JsonParseStatus::ok;
}
bool string_field(const ModelArena& model,ModelHandle root,const char* name,const char* value){
    ModelHandle field;ByteBuffer actual;
    return model.find(root,text(name),field)==ModelStatus::ok&&model.string(field,actual)==ModelStatus::ok&&same(actual,value);
}
bool int_field(const ModelArena& model,ModelHandle root,const char* name,int value){
    ModelHandle field;int actual=0;
    return model.find(root,text(name),field)==ModelStatus::ok&&model.integer(field,actual)==ModelStatus::ok&&actual==value;
}
bool bool_field(const ModelArena& model,ModelHandle root,const char* name,bool value){
    ModelHandle field;bool actual=false;
    return model.find(root,text(name),field)==ModelStatus::ok&&model.boolean(field,actual)==ModelStatus::ok&&actual==value;
}
int main(){
    NativeTestRegistry registry;
    if(registry.register_case(1,text("good"),good)!=NativeTestStatus::ok||
       registry.register_case(2,text("bad"),bad)!=NativeTestStatus::ok||
       registry.register_case(3,text("empty"),empty_case)!=NativeTestStatus::ok||
       registry.register_case(4,text("invalid"),invalid)!=NativeTestStatus::ok||
       registry.register_case(5,text("limited"),limited)!=NativeTestStatus::ok)return 1;
    NativeTestSummary summary;
    if(registry.run(summary)!=NativeTestStatus::ok||summary.all_passed()||summary.registered!=5u||
       summary.executed!=5u||summary.passed!=1u||summary.failed!=4u||summary.assertions!=69u||
       summary.failures!=3u||summary.empty_cases!=1u||summary.limited_cases!=1u||summary.invalid_diagnostic_cases!=1u)return 2;
    NativeTestReportBuffer output;NativeTestReportResult report;
    if(serialize_test_report(registry,summary,output,report,6)!=NativeTestReportStatus::ok||
       report.case_records!=5u||report.diagnostic_records!=2u||report.summary_records!=1u||
       report.truncated_diagnostics!=1u||report.invalid_diagnostic_records!=1u||
       report.model_nodes!=68u||report.escape_sequences!=3u||
       report.committed_bytes!=static_cast<unsigned int>(output.size())||report.json_bytes+8u!=report.committed_bytes)return 3;
    int offset=0;ModelArena model;ModelHandle root;
    if(!line(output,offset,model)||model.root(root)!=ModelStatus::ok||
       !string_field(model,root,"kind","case")||!int_field(model,root,"id",1)||
       !string_field(model,root,"state","passed")||!int_field(model,root,"assertions",2)||
       !int_field(model,root,"failures",0)||!bool_field(model,root,"diagnosticValid",true))return 4;
    if(!line(output,offset,model)||model.root(root)!=ModelStatus::ok||
       !string_field(model,root,"kind","case")||!int_field(model,root,"id",2)||
       !string_field(model,root,"state","failed")||!int_field(model,root,"failures",2))return 5;
    if(!line(output,offset,model)||model.root(root)!=ModelStatus::ok||
       !string_field(model,root,"kind","diagnostic")||!int_field(model,root,"id",2)||
       !int_field(model,root,"originalBytes",10)||!int_field(model,root,"shownBytes",4)||
       !bool_field(model,root,"truncated",true))return 6;
    ModelHandle message;ByteBuffer shown;unsigned int byte=0;
    if(model.find(root,text("message"),message)!=ModelStatus::ok||model.string(message,shown)!=ModelStatus::ok||
       shown.size()!=4||!shown.try_read(0,byte)||byte!=65u||!shown.try_read(1,byte)||byte!=34u||
       !shown.try_read(2,byte)||byte!=92u||!shown.try_read(3,byte)||byte!=10u)return 7;
    if(!line(output,offset,model)||model.root(root)!=ModelStatus::ok||
       !int_field(model,root,"id",3)||!string_field(model,root,"state","failed")||
       !int_field(model,root,"assertions",0)||!int_field(model,root,"failures",0))return 8;
    if(!line(output,offset,model)||model.root(root)!=ModelStatus::ok||
       !int_field(model,root,"id",4)||!bool_field(model,root,"diagnosticValid",false))return 9;
    if(!line(output,offset,model)||model.root(root)!=ModelStatus::ok||
       !string_field(model,root,"kind","diagnostic")||!int_field(model,root,"id",4)||
       !bool_field(model,root,"diagnosticValid",false)||
       model.find(root,text("message"),message)!=ModelStatus::not_found||
       model.find(root,text("originalBytes"),message)!=ModelStatus::not_found)return 10;
    if(!line(output,offset,model)||model.root(root)!=ModelStatus::ok||
       !int_field(model,root,"id",5)||!int_field(model,root,"assertions",64)||
       !int_field(model,root,"failures",0)||!bool_field(model,root,"assertionLimit",true))return 11;
    if(!line(output,offset,model)||model.root(root)!=ModelStatus::ok||
       !string_field(model,root,"kind","summary")||!int_field(model,root,"registered",5)||
       !int_field(model,root,"executed",5)||!int_field(model,root,"passed",1)||!int_field(model,root,"failed",4)||
       !int_field(model,root,"assertions",69)||!int_field(model,root,"failures",3)||
       !int_field(model,root,"limitedCases",1)||!int_field(model,root,"emptyCases",1)||
       !int_field(model,root,"invalidDiagnosticCases",1)||offset!=output.size())return 12;
    NativeTestReportBuffer full;
    if(serialize_test_report(registry,summary,full,report)!=NativeTestReportStatus::ok||
       report.truncated_diagnostics!=0u||report.escape_sequences!=4u||full.size()<=output.size())return 13;
    NativeTestReportBuffer repeat;
    if(serialize_test_report(registry,summary,repeat,report,6)!=NativeTestReportStatus::ok||repeat.size()!=output.size())return 14;
    for(int i=0;i<repeat.size();++i){unsigned int a=0,b=0;if(!repeat.try_read(i,a)||!output.try_read(i,b)||a!=b)return 15;}
    return 42;
}
