struct First { int field; };
struct Second { int field; };
struct Stable { int field; };
int Stable::*independent_member;
int* independent_pointer;
using Selected = NATIVE_OWNER;
int Selected::*changing_member;
