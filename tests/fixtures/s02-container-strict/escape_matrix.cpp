// SPDX-License-Identifier: Apache-2.0
#include <cx/core/bounded_matrix_view.hpp>
#include <array>
// Compile-only: the matrix is a view; its element is still borrowed from local.
cx::Result<std::reference_wrapper<int>> bad() {
    std::array<int,1> local{42};
    auto view=cx::BoundedMatrixView<int>::make(local,1,1,1,1);
    if(!view) return cx::Unexpected(view.error());
    return view->at(0,0);
}
