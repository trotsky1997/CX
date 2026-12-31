#include <span>
int main() {
    std::span<const int> rejected(std::array<int,2>{{1,2}});
    return 0;
}
