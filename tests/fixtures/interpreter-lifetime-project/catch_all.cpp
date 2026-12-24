int main() {
    try { throw 3.0; }
    catch (int) { return -1; }
    catch (...) { return 42; }
}
