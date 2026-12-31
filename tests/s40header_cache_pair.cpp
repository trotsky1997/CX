// SPDX-License-Identifier: Apache-2.0
// Compile only with the trusted, matching pre-H2 cache header. The two
// versions share all prerequisites but their readers live in separate
// namespaces. Time normalization only, never use either result for reuse.
#include "native_incremental_cache.hpp"
#include <chrono>
#include <ctime>
#include <iostream>

namespace before {
using namespace ::cx;
#include S40HEADER_CACHE_BEFORE
} // namespace before

namespace {
using Clock=std::chrono::steady_clock;
using namespace cx;
struct Time {
    std::clock_t cpu=0;
    Clock::duration wall{};
    std::size_t accepted=0;
    template<typename Reader>
    auto parse(const string& data,const string& source,int edition) {
        const auto begin=Clock::now();
        const auto ticks=std::clock();
        auto value=Reader(data).read(source,edition);
        cpu+=std::clock()-ticks;
        wall+=Clock::now()-begin;
        accepted+=bool(value);
        return value;
    }
    Json result()const {
        return {{"cpuMs",1000.0*cpu/CLOCKS_PER_SEC},{"wallMs",std::chrono::duration<double,std::milli>(wall).count()}};
    }
};
} // namespace

int main() {
    using Old=before::cx::native_dependency_detail::Reader;
    using New=cx::native_dependency_detail::Reader;
    std::size_t reports=0,bytes=0,length=0,source_length=0;
    int edition=0;
    Time old,current;
    for(;;) {
        if(!(std::cin>>length>>source_length>>edition)||std::cin.get()!='\n')return 1;
        if(!length) {
            if(source_length||edition||std::cin.peek()!=std::char_traits<char>::eof())return 2;
            break;
        }
        if(length>8*1024*1024||!source_length||source_length>4096||edition<=0)return 3;
        string source(source_length,' '),data(length,' ');
        if(!std::cin.read(source.data(),source.size()).read(data.data(),data.size()))return 4;
        std::optional<before::cx::native_dependency_detail::Projection> a;
        if(reports%2)a=old.parse<Old>(data,source,edition);
        const auto b=current.parse<New>(data,source,edition);
        if(!(reports%2))a=old.parse<Old>(data,source,edition);
        if(bool(a)!=bool(b))return 5;
        if(a) {
            if(a->inputs.size()!=b->inputs.size()||a->absent!=b->absent||a->report!=b->report)return 6;
            for(std::size_t i=0;i<a->inputs.size();++i) {
                const auto& l=a->inputs[i];
                const auto& r=b->inputs[i];
                if(l.name!=r.name||l.digest!=r.digest||l.device!=r.device||l.inode!=r.inode||l.bytes!=r.bytes)return 7;
            }
        }
        ++reports;bytes+=length;
    }
    if(!reports||!old.accepted)return 8;
    std::cout<<Json{{"reports",reports},{"bytes",bytes},{"projected",current.accepted},{"reusable",false},
                    {"before",old.result()},{"after",current.result()}}.dump()<<"\n";
}
