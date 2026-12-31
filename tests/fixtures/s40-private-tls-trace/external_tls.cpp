// SPDX-License-Identifier: Apache-2.0
thread_local constinit int public_tls = 17;
int main() { return public_tls; }
