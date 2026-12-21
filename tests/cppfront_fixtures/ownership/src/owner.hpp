#pragma once
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using Text = std::string;
using View = std::string_view;
using Values = std::vector<int>;
using Span = std::span<const int>;
using Token = std::unique_ptr<int>;

[[cx::returns_borrowed_from(1)]] const Text& cpp_ref(const Text&);
[[cx::returns_borrowed_from(1)]] View cpp_view(const Text&);
[[cx::returns_borrowed_from(1)]] Span cpp_span(const Values&);
int cpp_use(const View&);
int cpp_range(const Span&);
Token cpp_make();
int cpp_peek(const Token&);
int cpp_take(Token);

[[cx::returns_borrowed_from(1)]] View relay_text(const Text&);
[[cx::returns_borrowed_from(1)]] Span relay_span(const Values&);
int last_uses();
int relay_token(Token);
int renew_token();
int throw_token(bool);
int check_owners();

Text cpp_initial(bool);
void cpp_handoff(const Text&);
int cpp_observe(const Text&);
