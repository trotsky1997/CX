// SPDX-License-Identifier: Apache-2.0
#include "cps_model_operation.hpp"
int main(){const std::string value("inspect");return cx::cps_model_operation(cx::borrow_cps_model_operation(static_cast<const std::string&&>(value)))?42:1;}
