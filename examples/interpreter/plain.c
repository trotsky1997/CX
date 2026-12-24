/* An ordinary C input: cx run --mode interpret --json plain.c */
int main(void) {
    int result = 0;
    for (int index = 0; index < 6; ++index) result += 7;
    return result;
}
