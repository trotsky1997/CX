int lookup(int i) {
    int data[200]{};
    if (0 <= i && i < 100) return data[2 * i + 1];
    return 0;
}
