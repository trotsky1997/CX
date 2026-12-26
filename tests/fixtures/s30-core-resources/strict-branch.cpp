#include <cx/core/resource_slot.hpp>
int read_slot(bool choose) {
    cx::ResourceSlot storage{.vacant=0};
    if(choose)storage.value=42;
    return storage.value;
}
int main(){return read_slot(true);}
