#pragma once
#ifdef BUILDING_BRIDGE
#define BRIDGE_API __declspec(dllexport)
#else
#define BRIDGE_API __declspec(dllimport)
#endif
extern "C" BRIDGE_API int bridge_answer();
