#include <cx/test/native_test.hpp>
#include <cx/test/native_test_report.hpp>
#include <cx/logging/native_log.hpp>
#include <cx/model/native_model.hpp>

using cx::ByteBuffer;
using cx::JsonWire;
using cx::ModelArena;
using cx::ModelHandle;
using cx::ModelStatus;
using cx::JsonParseStatus;
using cx::JsonParseResult;
using cx::LogStatus;
using cx::LogLevel;
using cx::LogExposure;
using cx::NativeLogRecord;
using cx::NativeLogSink;
using cx::NativeLogWork;
using namespace cx::test;

static bool load(ByteBuffer& out,const char* s) {
    out.clear();
    for(int i=0;s[i];++i)if(!out.try_append(static_cast<unsigned>(static_cast<unsigned char>(s[i]))))return false;
    return true;
}
static bool equal(const ByteBuffer& bytes,const char* value,int n) {
    if(bytes.size()!=n)return false;
    for(int i=0;i<n;++i) {
        unsigned byte=0;
        if(!bytes.try_read(i,byte)||byte!=static_cast<unsigned>(static_cast<unsigned char>(value[i])))return false;
    }
    return true;
}
static bool find(const ModelArena& model,ModelHandle owner,const char* name,ModelHandle& out) {
    ByteBuffer key;
    return load(key,name)&&model.find(owner,key,out)==ModelStatus::ok;
}
static bool integer(const ModelArena& model,ModelHandle owner,const char* key,int expected) {
    ModelHandle value;
    int observed=0;
    return find(model,owner,key,value)&&model.integer(value,observed)==ModelStatus::ok&&observed==expected;
}
static bool boolean(const ModelArena& model,ModelHandle owner,const char* key,bool expected) {
    ModelHandle value;
    bool observed=false;
    return find(model,owner,key,value)&&model.boolean(value,observed)==ModelStatus::ok&&observed==expected;
}
static bool string(const ModelArena& model,ModelHandle owner,const char* key,const char* expected,int n) {
    ModelHandle value;
    ByteBuffer observed;
    return find(model,owner,key,value)&&model.string(value,observed)==ModelStatus::ok&&equal(observed,expected,n);
}
static bool parse(const JsonWire& wire,ModelArena& model) {
    JsonParseResult report{};
    return cx::parse_json(wire,model,report)==JsonParseStatus::ok&&report.bytes_examined==wire.size();
}
static bool wire_equal(const JsonWire& wire,const char* expected,int n) {
    if(wire.size()!=n)return false;
    for(int i=0;i<n;++i) {
        unsigned out=0;
        if(!wire.try_read(i,out)||out!=static_cast<unsigned>(static_cast<unsigned char>(expected[i])))return false;
    }
    return true;
}

static bool make_log(NativeLogRecord& record) {
    ByteBuffer event,key,value;
    if(!load(event,"case_event") || record.begin(LogLevel::warn,event)!=LogStatus::ok)return false;
    if(!load(key,"text"))return false;
    const unsigned payload[10]{65,34,92,10,240,159,153,130,0,90};
    for(int i=0;i<10;++i)if(!value.try_append(payload[i]))return false;
    if(record.add_text(key,value,LogExposure::public_value)!=LogStatus::ok ||
       record.add_text(key,value,LogExposure::public_value)!=LogStatus::duplicate_field)return false;
    if(!load(key,"private") || !load(value,"fixture-hidden") ||
       record.add_text(key,value)!=LogStatus::ok ||
       !load(key,"count") || record.add_integer(key,42,LogExposure::public_value)!=LogStatus::ok ||
       !load(key,"active") || record.add_boolean(key,true,LogExposure::public_value)!=LogStatus::ok)return false;
    ByteBuffer invalid;
    if(!load(key,"invalid") || !invalid.try_append(0xc0) ||
       record.add_text(key,invalid,LogExposure::public_value)!=LogStatus::invalid_value ||
       !load(event,"invalid event") || record.begin(LogLevel::warn,event)!=LogStatus::invalid_name)return false;
    return record.field_count()==4 && record.redacted_count()==1 && record.ready();
}

static bool check_log(const JsonWire& wire,int sequence) {
    ModelArena model;
    ModelHandle root,fields;
    if(!parse(wire,model)||model.root(root)!=ModelStatus::ok||
       !integer(model,root,"seq",sequence)||!string(model,root,"level","warn",4)||
       !string(model,root,"event","case_event",10)||!find(model,root,"fields",fields))return false;
    int count=0;
    if(model.size(fields,count)!=ModelStatus::ok||count!=4 ||
       !string(model,fields,"text","A\"\\\n\xf0\x9f\x99\x82\0Z",10)||
       !integer(model,fields,"count",42)||!boolean(model,fields,"active",true))return false;
    // The actual redacted representation is checked below after the
    // public contract's exact redaction marker is frozen.
    return string(model,fields,"private","[REDACTED]",10);
}

static bool logging() {
    NativeLogRecord record;
    if(!make_log(record))return false;
    NativeLogSink sink;
    if(!sink.try_set_capacity(4)||sink.capacity()!=4||sink.last_sequence()!=0)return false;
    JsonWire wire,tiny;
    if(!tiny.try_set_capacity(1)||!tiny.try_append(88))return false;
    int sequence=-1;
    for(int round=0;round<8;++round) {
        for(int i=0;i<4;++i)if(sink.emit(record)!=LogStatus::ok)return false;
        if(sink.pending()!=4||sink.emit(record)!=LogStatus::full||sink.last_sequence()!=(round+1)*4)return false;
        if(round==0) {
            unsigned sentinel=0;
            if(sink.pop(tiny,sequence)!=LogStatus::capacity || sequence!=-1 ||
               !tiny.try_read(0,sentinel)||sentinel!=88||sink.pending()!=4)return false;
        }
        for(int i=0;i<4;++i) {
            if(sink.pop(wire,sequence)!=LogStatus::ok||sequence!=round*4+i+1||!check_log(wire,sequence))return false;
        }
        int old=sequence;
        if(sink.pop(wire,sequence)!=LogStatus::empty||sequence!=old||sink.pending()!=0||
           !check_log(wire,old))return false;
    }
    NativeLogRecord invalid;
    if(sink.emit(invalid)!=LogStatus::invalid_record || sink.last_sequence()!=32)return false;
    NativeLogWork work{};
    sink.observe(work);
    return work.emit_attempts==41&&work.accepted==32&&work.backpressure==8&&work.invalid_records==1&&
        work.serialization_refusals==0&&work.sequence_refusals==0&&work.serialized_bytes==3968&&
        work.stored_bytes==4279&&work.escape_sequences==128&&work.redacted_fields==32&&
        work.drained==32&&work.output_bytes==4279&&work.drain_refusals==9&&work.peak_pending==4&&!work.saturated;
}
static void passing(NativeTestCase& test) noexcept {
    // A newly owned logger and assertion context for each actual callback.
    NativeLogRecord record;
    NativeLogSink sink;
    JsonWire wire;
    int sequence=-1;
    const bool fresh=sink.last_sequence()==0&&sink.pending()==0;
    const bool result=make_log(record)&&sink.emit(record)==LogStatus::ok&&
        sink.pop(wire,sequence)==LogStatus::ok&&sequence==1&&check_log(wire,1);
    (void)test.expect(fresh);
    (void)test.expect(result);
}
static void failing(NativeTestCase& test) noexcept {
    ByteBuffer message;
    const unsigned payload[10]{65,34,92,10,240,159,153,130,0,90};
    for(int i=0;i<10;++i)(void)message.try_append(payload[i]);
    (void)test.expect(true);
    (void)test.expect(false,message);
    (void)load(message,"ignored-second");
    (void)test.expect(false,message);
}
static void empty_case(NativeTestCase&) noexcept {}
static void limited(NativeTestCase& test) noexcept {
    for(int i=0;i<65;++i)(void)test.expect(true);
}
static void bad_diagnostic(NativeTestCase& test) noexcept {
    ByteBuffer invalid;
    (void)invalid.try_append(0xc0);(void)invalid.try_append(0x80);
    (void)test.expect(false,invalid);
}
static bool register_suite(NativeTestRegistry& registry,NativeTestSummary& summary) {
    ByteBuffer name;
    const char* names[8]{"pass_one","pass_two","pass_three","pass_four","real_fail","empty","limited","invalid_diag"};
    if(!registry.try_set_capacity(8) || !load(name,"bad name") ||
       registry.register_case(1,name,passing)!=NativeTestStatus::invalid_name)return false;
    for(int i=0;i<8;++i) {
        if(!load(name,names[i]))return false;
        NativeTestFunction function=i<4?passing:i==4?failing:i==5?empty_case:i==6?limited:bad_diagnostic;
        if(registry.register_case(i+1,name,function)!=NativeTestStatus::ok)return false;
    }
    if(!load(name,"extra") || registry.register_case(9,name,passing)!=NativeTestStatus::capacity ||
       registry.register_case(1,name,passing)!=NativeTestStatus::duplicate_id ||
       !load(name,"pass_one") || registry.register_case(9,name,passing)!=NativeTestStatus::duplicate_name ||
       registry.size()!=8 || registry.run(summary)!=NativeTestStatus::ok || !registry.completed() ||
       summary.registered!=8 || summary.executed!=8 || summary.passed!=4 || summary.failed!=4 ||
       summary.assertions!=76 || summary.failures!=3 || summary.limited_cases!=1 ||
       summary.empty_cases!=1 || summary.invalid_diagnostic_cases!=1 || summary.all_passed())return false;
    for(int i=0;i<8;++i) {
        NativeTestResult result;
        if(!registry.try_result(i,result)||result.id!=i+1||
           result.state!=(i<4?NativeTestState::passed:NativeTestState::failed))return false;
        const unsigned checks=i<4?2u:i==4?3u:i==5?0u:i==6?64u:1u;
        const unsigned failures=i==4?2u:i==7?1u:0u;
        if(result.assertions!=checks||result.failures!=failures||
           result.assertion_limit!=(i==6)||result.diagnostic_valid!=(i!=7))return false;
        if(i==4) {
            if(!equal(result.first_diagnostic,"A\"\\\n\xf0\x9f\x99\x82\0Z",10))return false;
        }else if(!result.first_diagnostic.empty())return false;
    }
    NativeTestSummary prior=summary;
    return registry.run(summary)==NativeTestStatus::already_run &&
        summary.passed==prior.passed&&summary.assertions==prior.assertions&&registry.size()==8;
}

static bool report_line(ModelArena& model,int line) {
    ModelHandle root;
    if(model.root(root)!=ModelStatus::ok)return false;
    if(line<=4||(line>=6&&line<=8)) {
        if(line>=6)--line;
        const char* names[8]{"pass_one","pass_two","pass_three","pass_four","real_fail","empty","limited","invalid_diag"};
        const int lengths[8]{8,8,10,9,9,5,7,12};
        const int checks=line<4?2:line==4?3:line==5?0:line==6?64:1;
        const int failures=line==4?2:line==7?1:0;
        return string(model,root,"kind","case",4)&&integer(model,root,"id",line+1)&&
            string(model,root,"name",names[line],lengths[line])&&
            string(model,root,"state",line<4?"passed":"failed",6)&&
            integer(model,root,"assertions",checks)&&integer(model,root,"failures",failures)&&
            boolean(model,root,"assertionLimit",line==6)&&boolean(model,root,"diagnosticValid",line!=7);
    }
    if(line==5) {
        return string(model,root,"kind","diagnostic",10)&&integer(model,root,"id",5)&&
            boolean(model,root,"diagnosticValid",true)&&string(model,root,"message","A\"\\\n",4)&&
            integer(model,root,"originalBytes",10)&&integer(model,root,"shownBytes",4)&&boolean(model,root,"truncated",true);
    }
    if(line==9) {
        ModelHandle missing;
        return string(model,root,"kind","diagnostic",10)&&integer(model,root,"id",8)&&
            boolean(model,root,"diagnosticValid",false)&&!find(model,root,"message",missing)&&
            !find(model,root,"originalBytes",missing)&&!find(model,root,"shownBytes",missing);
    }
    return line==10&&string(model,root,"kind","summary",7)&&integer(model,root,"registered",8)&&
        integer(model,root,"executed",8)&&integer(model,root,"passed",4)&&integer(model,root,"failed",4)&&
        integer(model,root,"assertions",76)&&integer(model,root,"failures",3)&&
        integer(model,root,"limitedCases",1)&&integer(model,root,"emptyCases",1)&&integer(model,root,"invalidDiagnosticCases",1);
}

static bool report_work() {
    NativeTestRegistry registry;
    NativeTestSummary summary{};
    if(!register_suite(registry,summary))return false;
    NativeTestReportBuffer buffer;
    NativeTestReportResult work{};
    if(serialize_test_report(registry,summary,buffer,work,6)!=NativeTestReportStatus::ok ||
       work.case_records!=8||work.diagnostic_records!=2||work.summary_records!=1||
       work.truncated_diagnostics!=1||work.invalid_diagnostic_records!=1||
       work.model_nodes!=95||work.escape_sequences!=3||
       work.committed_bytes!=buffer.size()||work.candidate_bytes!=buffer.size()||
       work.json_bytes+11!=buffer.size())return false;
    // Parse actual JSON lines with the previously accepted production
    // Native JSON codec; no textual substring pretending a value.
    int count=0;
    JsonWire line;
    for(int i=0;i<buffer.size();++i) {
        unsigned byte=0;
        if(!buffer.try_read(i,byte))return false;
        if(byte==10) {
            ModelArena model;
            if(!parse(line,model)||!report_line(model,count++))return false;
            line.clear();
        } else if(!line.try_append(byte))return false;
    }
    if(count!=11||line.size()!=0)return false;
    NativeTestReportBuffer tiny;
    if(!tiny.try_set_capacity(8)||!tiny.try_append(88))return false;
    if(serialize_test_report(registry,summary,tiny,work,6)!=NativeTestReportStatus::capacity||
       tiny.size()!=1||work.committed_bytes!=0)return false;
    unsigned prior=0;
    if(!tiny.try_read(0,prior)||prior!=88)return false;
    // Invalid caller-supplied summary cannot publish fabricated results.
    NativeTestReportBuffer previous=buffer;
    NativeTestSummary forged=summary;
    ++forged.passed;
    if(serialize_test_report(registry,forged,buffer,work,6)!=NativeTestReportStatus::invalid_suite ||
       buffer.size()!=previous.size()||work.committed_bytes!=0)return false;
    for(int i=0;i<buffer.size();++i) {
        unsigned before=0,after=0;
        if(!previous.try_read(i,before)||!buffer.try_read(i,after)||before!=after)return false;
    }
    return true;
}
int main() {
    if(!logging())return 1;
    if(!report_work())return 2;
    return 42;
}

