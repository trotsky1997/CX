#include <cx/core/resource_slot.hpp>
int main() {
    cx::ResourceSlot storage{.vacant=0};
    storage.value=17;
    int first=storage.value;
    storage.vacant=0;
    storage.value=42;
    int answer=storage.value;
    storage.vacant=0;
    if(first!=17)return 1;
    return answer;
}
