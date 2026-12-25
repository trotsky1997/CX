// SPDX-License-Identifier: Apache-2.0
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <variant>
import cx.logging;
import cx.test;

namespace {
using namespace cx::logging;
using namespace cx::test;
cx::logging::Event sample(const char* category,std::uint64_t value) {
    cx::logging::Event e;
    e.level=Level::info; e.category=category;
    e.message=std::string_view(category)=="auth"?"synthetic original message":"public";
    e.fields={{"drop",std::string("synthetic-drop-fixture")},
              {"alias",std::string("synthetic-alias-fixture")},
              {"drop",std::string("synthetic-drop-duplicate")},
              {"value",value},{"same",true},{"same",std::string("owned\0value",11)}};
    return e;
}
void owned_pipeline(Context& c) {
    namespace fs=std::filesystem;
    auto root=std::getenv("CX_LOG_JSON_FIXTURE_ROOT");
    c.require(root && *root,"caller-owned fixture parent");
    auto file_path=fs::path(root)/"record.jsonl";
    auto ring=std::make_shared<RingSink>(2);
    auto file=FileSink::open(file_path,Format::json_lines);
    c.require(bool(file),"real log file");
    auto fanout=std::make_shared<FanoutSink>(2);
    c.require(bool(fanout->add(ring)) && bool(fanout->add(*file)),"real ring/file fanout");
    RedactionOptions rules;
    rules.fields={{"drop",std::nullopt},{"alias",FieldValue{std::string("masked")}}};
    rules.messages={{"auth","redacted"}};
    auto redacted=RedactingSink::create(fanout,rules);
    c.require(bool(redacted),"redacting sink created");
    rules.fields.clear(); rules.messages.clear();
    Logger logger(Level::trace);
    c.require(bool(logger.add_sink(*redacted)),"attach owning redactor");
    for(std::uint64_t value=1;value<=3;++value){
        auto event=sample(value==2?"public":"auth",value);
        auto result=logger.emit(event);
        c.check(result && result->accepted && result->sequence==value && result->failures.empty(),"actual ordered emit");
        c.check(event.fields.size()==6 && event.fields[0].name=="drop","caller event unchanged");
        event.fields.clear(); event.message.clear();
    }
    auto flushed=logger.flush();
    c.check(flushed.failures.empty(),"actual file flush");
    const auto snapshot=ring->snapshot_with_cursor();
    c.require(snapshot.events.size()==2,"ring retains two");
    c.check(snapshot.first_record==1 && snapshot.next_record==3 && ring->overwritten()==1,"actual cursor ownership");
    auto drained=ring->drain();
    c.check(drained.size()==2 && ring->snapshot().empty(),"drain actual ownership");
    c.check(snapshot.events[0].sequence==2 && snapshot.events[1].sequence==3 &&
        snapshot.events[0].message=="public" && snapshot.events[1].message=="redacted","previous snapshot survives drain");
    std::ifstream in(file_path,std::ios::binary);
    c.require(bool(in),"read actual emitted file");
    std::string raw{std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>()};
    auto decoded=read_json_events(raw);
    c.require(decoded && decoded->size()==3,"strict owning read of actual file");
    JsonReaderOptions limit; limit.max_events=2;
    auto rejected=read_json_events(raw,limit);
    c.require(!rejected && rejected.error().code==JsonReaderErrorCode::limit && rejected.error().line==3,"later event budget refused");
    auto blank=read_json_events(raw+"\n");
    c.require(!blank && blank.error().code==JsonReaderErrorCode::empty && blank.error().line==4,"strict blank line rejected");
    c.check(raw.find("synthetic-drop")==std::string::npos && raw.find("synthetic-alias")==std::string::npos &&
        raw.find("synthetic original")==std::string::npos,"redacted fixture content absent");
    raw.assign(200,'x');
    for(std::size_t i=0;i<decoded->size();++i){
        const auto& e=(*decoded)[i];
        c.require(e.fields.size()==4,"four owned decoded fields");
        c.check(e.sequence==i+1 && e.message==(i==1?"public":"redacted"),"decoded metadata and exact redacted message");
        c.check(e.fields[0].name=="alias" && e.fields[0].value==FieldValue{std::string("masked")} &&
            e.fields[1].name=="value" && e.fields[1].value==FieldValue{std::uint64_t(i+1)} &&
            e.fields[2].name=="same" && e.fields[2].value==FieldValue{true} &&
            e.fields[3].name=="same" && e.fields[3].value==FieldValue{std::string("owned\0value",11)},
            "owning typed order duplicate names and NUL survive input mutation");
    }
    std::cout<<"decoded="<<decoded->size()<<";ring="<<snapshot.events.size()
      <<";overwritten="<<ring->overwritten()<<";drained="<<drained.size()
      <<";limit-line="<<rejected.error().line<<";blank-line="<<blank.error().line;
}
}
int main(int argc,char** argv) {
    Registry tests;
    if(!tests.add_function("logging","owned-json-pipeline",owned_pipeline)) return 2;
    return run_main(tests,argc,argv,std::cout,std::cerr);
}
