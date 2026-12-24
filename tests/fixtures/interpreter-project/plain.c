/* Real C source fixture. It must never be lowered as C++. */
#ifdef __cplusplus
#error interpretation must use the native C frontend
#endif
#if !defined(__STDC_VERSION__) || __STDC_VERSION__ < 202000L
#error standalone interpretation defaults to C23
#endif
int main(void) {
    int total = 0;
    for (int i = 0; i < 7; ++i) total += 6;
    return total;
}
