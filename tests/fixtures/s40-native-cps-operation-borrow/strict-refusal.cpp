// SPDX-License-Identifier: Apache-2.0
#include "cps_model_operation.hpp"
int main(){std::string owner("inspect");return cx::cps_model_operation(cx::borrow_cps_model_operation(owner))?42:1;}
