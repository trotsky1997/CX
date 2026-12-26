#include <cx/core/scalar_collection_storage.hpp>
int main() {
    cx::ScalarCollectionStorage slots{17,23,7,0,0,0,0,0,0,0,0,0,0,0,0,0};
    return slots[16];
}
