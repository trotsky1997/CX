// Ordinary C++ source: catch/rethrow must keep the same payload and destroy
// only the objects that completed construction, in reverse lexical order.
int order = 0;
int living = 0;
struct Guard {
    int id;
    explicit Guard(int value) : id(value) { ++living; }
    ~Guard() noexcept { order = order * 10 + id; --living; }
};
void nested() {
    Guard outside(1);
    try {
        Guard inside(2);
        throw 7;
    } catch (int& value) {
        if (order != 2 || living != 1) throw 100;
        Guard handler(3);
        ++value;
        throw;
    }
}
int main() {
    try { nested(); }
    catch (int value) { return value == 8 && order == 231 && living == 0 ? 42 : -1; }
    return -2;
}
