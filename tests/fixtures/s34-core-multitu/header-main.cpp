#include <cx/core/strict.hpp>
extern "C" int core_header_seed() noexcept;
extern "C" int core_header_read(const int& value) noexcept;
int main() {
    const int owner=core_header_seed();
    int answer=core_header_read(owner);
    if(answer!=42)return 1;
    return answer;
}
