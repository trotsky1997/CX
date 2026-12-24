// SPDX-License-Identifier: Apache-2.0
// Future native test; its argument must explicitly identify cxdbg_stack_child.
// The implementation work does not compile or start this program.
#include "../src/cxdbg.hpp"
#include <algorithm>
#include <functional>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace cx::debug;
namespace {
void require(bool value,const char* message) { if(!value) throw std::runtime_error(message); }
std::uint64_t stopped(Engine& engine) {
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(10);
    while(std::chrono::steady_clock::now()<deadline) {
        std::string error;
        const auto events=engine.poll(std::chrono::milliseconds(20),error);
        if(!error.empty()) throw std::runtime_error(error);
        for(const auto& event:events) {
            if(event.kind==EventKind::stopped) return event.thread;
            if(event.kind==EventKind::exited) throw std::runtime_error("owned fixture exited before its intended stop");
        }
    }
    throw std::runtime_error("owned fixture did not reach its stop before the test deadline");
}
}
int main(int argc,char** argv) {
#if !(defined(__x86_64__) || defined(_M_X64)) || (!defined(_WIN32) && !defined(__linux__))
    (void)argc; (void)argv; return 77;
#else
    if(argc!=2) { std::cerr<<"usage: cxdbg-stack-native EXPLICIT_CXDBG_STACK_CHILD\n"; return 2; }
    try {
        auto engine=make_local_engine();
        if(!engine->supports_stack()) return 77;
        require(!engine->stack_trace(1,16).available,"idle engine must not inspect another process");
        LaunchOptions options;
        options.program=std::filesystem::absolute(std::filesystem::path(argv[1])).lexically_normal();
        options.directory=options.program.parent_path(); options.stop_on_entry=true;
        std::string error;
        if(!engine->launch(options,error)) throw std::runtime_error(error);
        auto thread=stopped(*engine);
        const auto entry=engine->stack_trace(thread,1);
        require(entry.available && entry.frames.size()==1 && entry.frames[0].pc && entry.frames[0].sp,
            "stopped native engine must capture actual nonzero PC/SP even when no frame chain exists at entry");
        require(!engine->stack_trace(std::numeric_limits<std::uint64_t>::max(),16).available,
            "a foreign thread identity must not reach native register/memory reads");
        if(!engine->resume(thread,error)) throw std::runtime_error(error);
        require(!engine->stack_trace(thread,16).available,"running owned program must not be read through stack_trace");
        thread=stopped(*engine);
        const auto trace=engine->stack_trace(thread,64);
        require(trace.available && trace.partial && !trace.frames.empty() && trace.frames.size()<=64 && !trace.reason.empty(),
            "native instruction stop must retain actual frame data and explicit bounded partial status");
        require(!trace.frames[0].return_address && trace.frames[0].pc && trace.frames[0].sp,
            "first frame is the captured instruction context rather than a saved caller address");
        for(std::size_t index=1;index<trace.frames.size();++index)
            require(trace.frames[index].return_address && trace.frames[index].pc && trace.frames[index].sp>trace.frames[index-1].sp,
                "saved callers come from progressing bounded frame links");
#ifdef _WIN32
        require(trace.frames[0].module_offset.has_value() && trace.frames[0].address_kind=="pe-rva",
            "a trap in the owned main image uses actual CREATE_PROCESS/VirtualQueryEx mapping evidence");
#else
        require(!trace.frames[0].module_offset,"unknown Linux load bias must preserve raw PC without a guessed offline address");
#endif
        require(!engine->stack_trace(thread,257).available,"capture count is bounded at the actual engine interface");
        if(!engine->terminate(error)) throw std::runtime_error(error);
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(10);
        while(engine->state()!=State::exited && std::chrono::steady_clock::now()<deadline) {
            (void)engine->poll(std::chrono::milliseconds(20),error);
            if(!error.empty()) throw std::runtime_error(error);
        }
        require(engine->state()==State::exited && !engine->stack_trace(thread,16).available,
            "terminated owned session cannot continue serving stack snapshots");
        return 0;
    } catch(const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
#endif
}
