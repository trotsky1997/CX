int order = 0;
int living = 0;
struct Guard {
    int id;
    explicit Guard(int value, bool fail = false) : id(value) {
        if (fail) throw value;
        ++living;
    }
    ~Guard() noexcept { order = order * 10 + id; --living; }
};
struct Pair {
    Guard first;
    Guard second;
    Pair() : first(1), second(2, true) {}
    ~Pair() noexcept { order = order * 10 + 9; }
};
int main() {
    try { Guard outside(4); Pair partial; }
    catch (int value) { return value == 2 && order == 14 && living == 0 ? 42 : -1; }
    return -2;
}
