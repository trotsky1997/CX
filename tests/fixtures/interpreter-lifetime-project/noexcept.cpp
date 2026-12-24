void fail() noexcept { throw 7; }
int main() {
    try { fail(); }
    catch (...) { return -1; }
    return -2;
}
