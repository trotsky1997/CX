#pragma once
#include <memory>
#include <string>

namespace bridge {
// A single ordinary C++ interface is visible at the definition and use sites.
int adjust(int value, int& total, bool& enabled);
int read_ref(const int& value);
int by_copy(int value);
int consume(int&& value);
std::string greet(const std::string& name);
std::string transfer(std::string&& name);
int with_output();
int forwarding();
int route_exception(int status);
int raise_in_cpp2(int status);
using Tracked = std::shared_ptr<int>;
int rollback_probe(const Tracked& token);
int existing_after_exception();
int cpp_rollback(const Tracked& token);
int second_unit(int value);

int cpp_adjust(int value, int& total, bool& enabled);
int cpp_probe(int& value);
int cpp_probe(int&& value);
std::string cpp_greet(const std::string& name);
int cpp_raise(int status);
int checks();
} // namespace bridge
