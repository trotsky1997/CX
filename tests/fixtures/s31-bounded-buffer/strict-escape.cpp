#include <cx/core/scalar_buffer_storage.hpp>
int& leak() {
    cx::ScalarBufferStorage cells{1,2,3,4};
    return cells[0];
}
int main(){return 0;}
