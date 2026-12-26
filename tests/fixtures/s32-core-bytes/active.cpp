#include <cx/core/byte_storage.hpp>
int main() {
    cx::ByteStorage bytes{0,255,128,127,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};
    bytes[63] = 42;
    if (bytes[0] != 0) return 1;
    if (bytes[1] != 255) return 2;
    if (bytes[2] != 128) return 3;
    return bytes[63];
}
