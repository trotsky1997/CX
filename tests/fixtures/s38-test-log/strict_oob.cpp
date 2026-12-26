#include <cx/test/native_test_storage.hpp>

int main() {
    cx::test::NativeTestResultStorage counters{0u,0u,0u,0u};
    return counters[4];
}
