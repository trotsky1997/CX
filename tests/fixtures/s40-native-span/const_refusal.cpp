#include <span>
int main() {
    const int owner[2]={1,2};
    std::span<int> rejected(owner);
    return 0;
}
