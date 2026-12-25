// SPDX-License-Identifier: Apache-2.0
#include <algorithm>
#include <chrono>
#include <iterator>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <stdexcept>
#include <vector>
import cx.logging;
import cx.test;

namespace {
using namespace cx::logging;
using namespace cx::test;
using namespace std::chrono_literals;
cx::logging::Event make_event(const char* text) {
    cx::logging::Event e; e.level=Level::info; e.category="rotation-test"; e.message=text; return e;
}
struct Reject final: Sink {
    Result<void> write(const cx::logging::Event&) override {
        return std::unexpected(Error{ErrorCode::io,"fixture write rejected"});
    }
    Result<void> flush() override { throw std::runtime_error("fixture flush exception"); }
};
void fanout_case(Context& c) {
    FanoutSink fanout(2);
    auto bad=fanout.add(std::make_shared<Reject>());
    auto memory=std::make_shared<MemorySink>(4);
    std::weak_ptr<MemorySink> owned=memory;
    auto good=fanout.add(memory);
    c.require(bad && good,"two ordered actual sinks");
    memory.reset();
    c.require(!owned.expired(),"fanout retains owning sink");
    auto full=fanout.add(std::make_shared<MemorySink>(1));
    c.check(!full && full.error().code==ErrorCode::full,"capacity is bounded");
    auto wrote=fanout.write_all(make_event("delivered"));
    auto flushed=fanout.flush_all();
    c.require(wrote.delivered==1 && wrote.failures.size()==1 && flushed.flushed==1 && flushed.failures.size()==1,
        "later sink succeeds independently of first failure");
    c.check(wrote.failures[0].message=="fixture write rejected" && flushed.failures[0].message=="fixture flush exception",
        "child typed and thrown failure retained");
    auto captured=owned.lock()->snapshot();
    c.require(captured.size()==1,"healthy sink actual record");
    c.check(captured[0].message=="delivered","owned original content");
    c.require(fanout.remove(*good),"remove owned child");
    c.check(owned.expired(),"fanout releases removed holder");
    auto remaining=fanout.write_all(make_event("not delivered"));
    c.check(remaining.delivered==0 && remaining.failures.size()==1,"remaining failing child");
    std::cout<<"write="<<wrote.delivered<<"/"<<wrote.failures.size()<<";flush="
             <<flushed.flushed<<"/"<<flushed.failures.size()<<";record="
             <<captured[0].message<<";remaining="<<remaining.delivered<<"/"<<remaining.failures.size();
}
void rotation_case(Context& c) {
    namespace fs=std::filesystem;
    const auto* path=std::getenv("CX_ROTATION_TEST_ROOT");
    c.require(path && *path,"caller-owned temporary fixture path");
    const auto root=fs::path(path), active=root/"active.log";
    auto archive=[&](unsigned i) { return root/("active.log.time."+std::to_string(i)); };
    c.require(fs::is_directory(root) && fs::is_regular_file(archive(1)),"owned caller fixture");
    auto now=std::chrono::steady_clock::time_point{};
    auto sink=TimeRotationSink::open(active,10s,2,Format::json_lines,[&]{return now;});
    c.require(bool(sink),"open actual file");
    auto& current=**sink;
    c.require(bool(current.write(make_event("first"))),"actual first write");
    now+=9s;
    c.require(bool(current.write(make_event("pre-boundary"))),"no early rotation");
    c.check(!fs::exists(archive(2)),"before deadline no owned archive");
    now+=1s;
    c.require(bool(current.write(make_event("second"))),"actual boundary rotation");
    c.check(fs::is_regular_file(archive(2)),"first owned archive");
    now+=10s;
    c.require(bool(current.write(make_event("third"))),"third generation");
    now+=10s;
    c.require(bool(current.write(make_event("fourth"))),"fourth generation");
    c.check(!fs::exists(archive(2)) && fs::exists(archive(1)) && fs::exists(archive(3)) && fs::exists(archive(4)),
        "only own oldest generation pruned");
    c.require(bool(current.flush()) && bool(current.close()) && bool(current.close()),"close idempotent");
    auto rejected=current.write(make_event("closed"));
    c.check(!rejected && rejected.error().code==ErrorCode::closed && !current.flush(),"closed sink rejects");
    now+=100s;
    c.require(bool(current.reopen()) && bool(current.write(make_event("reopened"))) && bool(current.close()),
        "reopen resets elapsed age");
    c.check(!fs::exists(archive(5)),"no immediate reopen rotation");
    auto invalid=TimeRotationSink::open(root/"invalid.log",0s,1);
    c.check(!invalid && !fs::exists(root/"invalid.log"),"invalid age refused without file");
    const auto plain=root/"plain.log";
    auto text=FileSink::open(plain,Format::text);
    auto record=format_event(make_event("plain"),Format::text);
    c.require(text && record,"direct text sink and formatter");
    c.check(std::count(record->begin(),record->end(),'\n')==1,"formatter single delimiter");
    c.require(bool((*text)->write(make_event("plain"))) && bool((*text)->write(make_event("plain"))) &&
        bool((*text)->flush()),"actual direct text writes");
    text->reset();
    std::ifstream plain_input(plain,std::ios::binary);
    const std::string plain_bytes{std::istreambuf_iterator<char>(plain_input),std::istreambuf_iterator<char>()};
    c.check(plain_bytes==*record+*record && std::count(plain_bytes.begin(),plain_bytes.end(),'\n')==2,
        "actual physical text records use exactly formatter delimiters");
    std::cout<<"boundary=10;pruned2="<<!fs::exists(archive(2))
             <<";retained3="<<fs::exists(archive(3))<<";retained4="<<fs::exists(archive(4))
             <<";unrelated1="<<fs::exists(archive(1))<<";no5="<<!fs::exists(archive(5))
             <<";plain-lines="<<std::count(plain_bytes.begin(),plain_bytes.end(),'\n');
}
}
int main(int argc,char** argv) {
    Registry tests;
    if(!tests.add_function("logging","fanout",fanout_case)||
       !tests.add_function("logging","time-rotation",rotation_case)) return 2;
    return run_main(tests,argc,argv,std::cout,std::cerr);
}
