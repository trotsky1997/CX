// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    Test test; test.label="probe"; test.timeout=9; test.args={"1"}; test.origin={"CMakeLists.txt",8,3};
    apply_test_labels(test,"fast;local",false);
    assert(test.labels==Strings({"fast","local"}));
    apply_test_labels(test,";slow;;suite:alpha;",true);
    assert(test.labels==Strings({"fast","local","slow","suite:alpha"}));
    apply_test_labels(test,"",true);
    apply_test_labels(test,";;",true);
    assert(test.labels==Strings({"fast","local","slow","suite:alpha"}));
    apply_test_labels(test,"with space;escaped\\;semicolon;fast",true);
    assert(test.labels==Strings({"fast","local","slow","suite:alpha","with space","escaped;semicolon","fast"}));
    apply_test_labels(test,"replacement",false);
    assert(test.labels==Strings{"replacement"});
    apply_test_labels(test,"",false);
    assert(test.labels.empty());
    apply_test_labels(test,"new",true);
    assert(test.labels==Strings{"new"});
    assert(test.label=="probe" && test.timeout==9 && test.args==Strings{"1"});
    assert(test.origin.file=="CMakeLists.txt" && test.origin.line==8 && test.origin.column==3);
}
