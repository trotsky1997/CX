using Selected = decltype(ARG);
char to_char(Selected value) { return value; }
int to_int(double value) { return value; }
float to_float(double value) { return value; }
int wider(char value) { return value; }
