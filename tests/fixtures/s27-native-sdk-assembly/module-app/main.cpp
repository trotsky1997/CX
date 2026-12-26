import cx.sdk;
int main() {
    if (cx_sdk_min(17,42) != 17) return 1;
    if (cx_sdk_max(17,42) != 42) return 2;
    if (cx_sdk_min(42,17) != 17) return 3;
    if (cx_sdk_max(42,17) != 42) return 4;
    return 42;
}
