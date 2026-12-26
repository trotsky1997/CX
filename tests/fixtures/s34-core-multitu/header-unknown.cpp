#include <cx/core/strict.hpp>
extern "C" int core_header_seed() noexcept;
extern "C" int missing_header_read(const int& value) noexcept;
int main() {
    const int owner=core_header_seed();
    return missing_header_read(owner);
}
