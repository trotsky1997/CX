/* cx run --mode interpret --entry add arguments.c -- i32:20 i32:22 */
int add(int left, int right) { return left + right; }

/* cx run --mode interpret --entry amplify arguments.c -- f64:1.25 */
double amplify(double value) { return value * 2.0; }

int main(void) { return 0; }
