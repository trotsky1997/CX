// SPDX-License-Identifier: Apache-2.0
template<class T> concept IntSized = sizeof(T) == sizeof(int);
template<IntSized T> T select(T value) { return value; }
int auxiliary() {
    return select(true);
}
