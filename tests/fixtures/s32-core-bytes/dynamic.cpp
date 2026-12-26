#include <cx/core/byte_storage.hpp>
int choose(int index) noexcept {
    cx::ByteStorage bytes{0,255,128,127,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};
    return bytes[index];
}
int main() { return choose(1); }
