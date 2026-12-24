int main() {
    int value = 0;
    for (int index = 0; index < 6; ++index) value += 7;
    return value == 42 ? 0 : 1;
}
