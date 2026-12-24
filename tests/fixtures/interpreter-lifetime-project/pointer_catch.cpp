int main() {
    int value = 42;
    try { throw &value; }
    catch (int* pointer) { return *pointer; }
    return -1;
}
