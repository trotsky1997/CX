#include <cx/core/strict.hpp>
extern "C" int core_header_seed() noexcept {
    cx::ScalarBufferStorage values{1,42,3,4};
    return values[4];
}
extern "C" int core_header_read(const int& value) noexcept {
    return value;
}
