int order = 0;
int living = 0;
struct Guard {
    int id;
    explicit Guard(int value) : id(value) { ++living; }
    ~Guard() noexcept { order = order * 10 + id; --living; }
};
int calculate() {
    Guard outside(9);
    for (int i = 1; i != 5; ++i) {
        Guard iteration(i);
        if (i == 1) continue;
        if (i == 3) break;
    }
    return 42;
}
int main() {
    int value = calculate();
    return value == 42 && order == 1239 && living == 0 ? 42 : -1;
}
