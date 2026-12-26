#include <cx/core/byte_storage.hpp>

int main() {
    cx::ByteStorage bytes{42};
    return bytes[0];
}
