// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <type_traits>
struct Number {
    int value;
    template<class Scalar,typename std::enable_if<std::is_scalar<Scalar>::value,int>::type=0>
    friend bool operator==(const Number& lhs,Scalar rhs) noexcept {
        return lhs.value==static_cast<int>(rhs);
    }
};
// Actual constraint shape for the other selected vendor spelling.
// Type classification alone does not establish validity of arbitrary
// comparison, conversion, pointer ownership or runtime ABI.
template<class Scalar> requires std::is_scalar_v<Scalar>
int query(Scalar) noexcept {return 42;}
