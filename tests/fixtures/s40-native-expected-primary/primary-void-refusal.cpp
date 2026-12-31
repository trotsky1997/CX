// SPDX-License-Identifier: Apache-2.0
#include "cxrt.hpp"
// The primary-only dependency has the actual forward declaration, not
// the public complete void specialization. Object construction must fail.
std::expected<void,cxrt::DispatchError> rejected;
int main(){return 42;}
