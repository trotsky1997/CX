// SPDX-License-Identifier: Apache-2.0
#include <cx/native_expected_alternative.hpp>
#include "dispatch_error.hpp"
// Actual production identities, not copied mirror records.
// No expected object, record object, address, reference or runtime trait.
using ValueAlternative=cx::rt::native_expected_detail::alternative<std::uint64_t>;
using ErrorAlternative=cx::rt::native_expected_detail::alternative<cxrt::DispatchError>;
using ValueCells=int[ValueAlternative::valid+1];
using ErrorCells=int[ErrorAlternative::valid+1];
int main(){
    ValueCells value{1,40};
    ErrorCells error{2,41};
    if(value[1]!=40)return 1;
    if(error[1]!=41)return 2;
    return 42;
}
