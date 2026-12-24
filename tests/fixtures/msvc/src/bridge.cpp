#include "bridge.hpp"
int base_answer();
extern "C" BRIDGE_API int bridge_answer() { return base_answer(); }
