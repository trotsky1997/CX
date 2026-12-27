#include <span>
int main() {
    int owner[2]={1,2};
    std::span<int,3> rejected(owner);
    return 0;
}
