using Selected = decltype(ARG);
Selected transform(Selected item) { return item; }
long independent(long item) { return item; }
auto caller() { return transform(ARG); }
long another() { return independent(7L); }
