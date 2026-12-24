int order = 0;
int living = 0;
int sequence = 0;
struct Element {
    int id;
    Element() : id(++sequence) {
        if (id == 3) throw id;
        ++living;
    }
    ~Element() noexcept { order = order * 10 + id; --living; }
};
int main() {
    try { Element partial[4]; }
    catch (int value) { return value == 3 && order == 21 && living == 0 ? 42 : -1; }
    return -2;
}
