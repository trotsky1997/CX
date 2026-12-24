#ifdef __cplusplus
#error this project selects the native C frontend
#endif
int main(void) {
    int result = 0;
    for (int index = 0; index < REPETITIONS; ++index) result += VALUE_PER_STEP;
    return result;
}
