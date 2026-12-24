#ifdef __cplusplus
#error project C source must not enter C++ lowering
#endif
#if !defined(EXPECTED_C_VERSION) || __STDC_VERSION__ != EXPECTED_C_VERSION
#error the existing native C standard/define settings must reach the frontend
#endif
int main(void) {
    int result = 0;
    for (int i = 0; i < 6; ++i) result += 7;
    return result;
}
