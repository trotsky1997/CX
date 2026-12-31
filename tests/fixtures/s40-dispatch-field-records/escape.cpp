#include "dispatch_error.hpp"
std::uint64_t& escaped(){
    cxrt::DispatchError error{cxrt::DispatchFailure::callback_failed,18446744073709551615ul};
    return error.index;
}
int main(){return 0;}
