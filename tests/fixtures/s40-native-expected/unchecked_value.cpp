#include <expected>
int main() {
    std::expected<unsigned,unsigned> value=std::unexpected(9u);
    return value.value();
}
