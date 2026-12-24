#pragma once
#include <bar.hpp>
#ifndef DEMO_CPS_VALUE
#error Missing CPS definition
#endif
inline int demo_answer() { return DEMO_CPS_VALUE + bar_value(); }
