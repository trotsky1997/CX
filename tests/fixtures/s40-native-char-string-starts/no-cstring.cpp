// SPDX-License-Identifier: Apache-2.0
#include <string>
int main(){const std::string owned("prefix");return owned.starts_with("pre")?42:1;}
