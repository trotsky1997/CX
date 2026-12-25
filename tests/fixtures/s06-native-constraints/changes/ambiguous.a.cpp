// SPDX-License-Identifier: Apache-2.0
template<class T> concept First = sizeof(T) == sizeof(int);
template<class T> concept Second = sizeof(T) > 0;
template<First T> T select(T value) { return value; }
template<Second T> T select(T value) { return value; }
int auxiliary() {
    return select(7);
}
