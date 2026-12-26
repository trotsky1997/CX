#include <expected>
struct Owner {
    int value;
    Owner(int v) noexcept:value(v) {}
    Owner(const Owner& other) noexcept:value(other.value) {}
    Owner& operator=(const Owner& other) noexcept { value=other.value;return *this; }
    ~Owner() noexcept {}
};
int main() {
    std::expected<Owner,unsigned> rejected=Owner(42);
    return 0;
}
