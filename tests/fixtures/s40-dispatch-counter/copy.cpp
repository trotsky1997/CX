#include "dispatch_counter.hpp"
int main(){cxrt::detail::DispatchCounter owner(0);cxrt::detail::DispatchCounter copied(owner);return 0;}
