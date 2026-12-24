// Native CXDBG source selection for the unified CX project source set.
#if defined(_WIN32)
#include "cxdbg_windows.cpp"
#elif defined(__linux__)
#include "cxdbg_linux.cpp"
#else
#include "cxdbg.hpp"
namespace cx::debug {
std::unique_ptr<Engine> make_local_engine() { return {}; }
}
#endif
