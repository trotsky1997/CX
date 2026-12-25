// SPDX-License-Identifier: Apache-2.0
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
import cx.logging;
import cx.test;
namespace {
using namespace cx::logging;
using namespace cx::test;
using namespace std::chrono_literals;
cx::logging::Event event(std::string message) {
    cx::logging::Event e;
    e.category="combined"; e.message=std::move(message); return e;
}
void combined(Context& c) {
    namespace fs=std::filesystem;
    const char* directory=std::getenv("CX_ROTATION_TEST_ROOT");
    c.require(directory && *directory,"caller temporary directory");
    const auto root=fs::path(directory), active=root/"active.log";
    auto archive=[&](int n){return root/("active.log.combined."+std::to_string(n));};
    c.require(fs::is_directory(root) && fs::is_regular_file(archive(1)),"unrelated archive seeded by probe");
    auto now=std::chrono::steady_clock::time_point{};
    auto opened=CombinedRotationSink::open(active,{1024,10s,2},Format::json_lines,[&]{return now;});
    c.require(bool(opened),"open combined physical sink");
    auto& sink=**opened;
    c.require(bool(sink.write(event("first"))),"write first record");
    c.require(fs::file_size(active)<1024 && !fs::exists(archive(2)),"no size rotation before age");
    now+=10s;
    c.require(bool(sink.write(event(std::string(1500,'L')))),"age rotates before oversized record");
    c.require(fs::exists(archive(2)) && fs::file_size(active)>1024,"actual archive from age");
    std::ifstream first(archive(2),std::ios::binary);
    c.require(bool(first),"read actual first archived bytes");
    std::cout<<std::string(std::istreambuf_iterator<char>(first),{});
    first.close();
    c.require(bool(sink.write(event("third"))),"size rotates with no elapsed advance");
    c.require(fs::exists(archive(3)) && fs::file_size(active)<1024,"actual archive from size");
    c.require(bool(sink.flush()) && bool(sink.close()) && bool(sink.close()),"flush close idempotent");
    c.require(!sink.write(event("closed")) && !sink.flush(),"closed write and flush rejected");
    now+=100s;
    c.require(bool(sink.reopen()) && bool(sink.write(event("fourth"))),"reopen resets time");
    c.require(!fs::exists(archive(4)),"no early archive after reopen");
    now+=10s;
    c.require(bool(sink.write(event("fifth"))) && bool(sink.close()),"elapsed archive after reopen");
    c.check(!fs::exists(archive(2)) && fs::exists(archive(1)) && fs::exists(archive(3)) && fs::exists(archive(4)),"retain 2 owned generations only");
    c.check(!CombinedRotationSink::open(root/"invalid.log",{0,0s,2}) && !fs::exists(root/"invalid.log"),"both disabled rejected before file");
    std::cout<<"{\"age\":10,\"size\":1024,\"retained\":2,\"pruned_old\":"<<std::boolalpha<<!fs::exists(archive(2))<<"}\n";
}
}
int main(int argc,char** argv) {
    Registry tests;
    if(!tests.add_function("logging","combined-rotation",combined))return 2;
    return run_main(tests,argc,argv,std::cout,std::cerr);
}
