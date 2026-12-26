#include <cx/core/scalar_collection_storage.hpp>
int main() {
    cx::ScalarCollectionStorage slots{17,23,7,0,0,0,0,0,0,0,0,0,0,0,0,0};
    slots[15] = 42;
    if (slots[0] != 17) return 1;
    if (slots[1] != 23) return 2;
    return slots[15];
}
