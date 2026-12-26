#include <cx/core/scalar_buffer_storage.hpp>
int at(unsigned index) {
    cx::ScalarBufferStorage cells{1,2,3,4};
    return cells[index];
}
int main(){return at(0u);}
