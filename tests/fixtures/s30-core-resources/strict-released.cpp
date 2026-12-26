#include <cx/core/resource_slot.hpp>
int main() {
    cx::ResourceSlot storage{.vacant=0};
    storage.value=42;
    storage.vacant=0;
    return storage.value;
}
