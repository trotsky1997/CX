// SPDX-License-Identifier: Apache-2.0
#pragma once
namespace cx::fmt::detail {
// Exactly the two-byte spellings whose adjacency changes tokenization.
// Only byte values are consumed; no owned string or escaping view.
constexpr bool joined_operator(char a, char b) noexcept {
    return (a=='+'&&(b=='+'||b=='=')) ||
           (a=='-'&&(b=='-'||b=='>'||b=='=')) ||
           (a==':'&&b==':') ||
           (a=='&'&&(b=='&'||b=='=')) ||
           (a=='|'&&(b=='|'||b=='=')) ||
           (a=='<'&&(b=='<'||b=='=')) ||
           (a=='>'&&(b=='>'||b=='=')) ||
           (a=='='&&b=='=') ||
           (a=='!'&&b=='=') ||
           (a=='*'&&b=='=') ||
           (a=='/'&&(b=='='||b=='*'||b=='/')) ||
           (a=='%'&&b=='=') ||
           (a=='^'&&b=='=') ||
           (a=='#'&&b=='#') ||
           (a=='.'&&b=='*');
}
} // namespace cx::fmt::detail
