#include <cx/native_physical_memory.hpp>
#include <cstdio>
#ifdef CX_DIRECT_MEMORY_HELPER
#include "native_physical_memory_detail.hpp"
using cx::native::detail::checked_physical_memory_bytes;
static bool exact_boundaries() noexcept {
    constexpr unsigned long long top=18446744073709551615ull;
    return checked_physical_memory_bytes(0,0)==0 &&
        checked_physical_memory_bytes(0,4096)==0 &&
        checked_physical_memory_bytes(1,0)==0 &&
        checked_physical_memory_bytes(1,1)==1 &&
        checked_physical_memory_bytes(top,1)==top &&
        checked_physical_memory_bytes(top,2)==0 &&
        checked_physical_memory_bytes(top/2,2)==top-1 &&
        checked_physical_memory_bytes(top/2+1,2)==0 &&
        checked_physical_memory_bytes(1,4294967295u)==4294967295ull &&
        checked_physical_memory_bytes(top/4294967295u,4294967295u)==top &&
        checked_physical_memory_bytes(top/4294967295u+1,4294967295u)==0 &&
        checked_physical_memory_bytes(1,4096)==4096 &&
        checked_physical_memory_bytes(2097152ull,4096)==8589934592ull &&
        checked_physical_memory_bytes(1099511627776ull,4096)==4503599627370496ull;
}
#endif
int main() {
#ifdef CX_DIRECT_MEMORY_HELPER
    if(!exact_boundaries())return 1;
#endif
    const unsigned long long measured=cxcrt_physical_memory_bytes();
    if(!measured)return 2;
    if(std::fwrite(&measured,1,sizeof measured,stdout)!=sizeof measured)return 3;
    if(std::fflush(stdout))return 4;
    return 42;
}
