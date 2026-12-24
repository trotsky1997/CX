#ifdef __cplusplus
#error this fixture requires the actual native C frontend
#endif
int add(int left, int right) { return left + right; }
double amplify(double value) { return value * 2.0; }
int main(void) { return 0; }
