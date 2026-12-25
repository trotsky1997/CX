struct Record {
    int field;
    int method(int param) {
        int local = param;
        return local;
    }
};
int ordinary(int arg) { return arg; }
