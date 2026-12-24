struct Guard {
    ~Guard() noexcept(false) { throw 2; }
};
void fail() {
    Guard alive;
    throw 1;
}
int main() {
    try { fail(); }
    catch (...) { return -1; }
    return -2;
}
