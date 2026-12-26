#include <cx/core/scalar_collection_storage.hpp>
int choose(int index) noexcept {
    cx::ScalarCollectionStorage slots{17,23,7,0,0,0,0,0,0,0,0,0,0,0,0,0};
    return slots[index];
}
int main() { return choose(1); }
