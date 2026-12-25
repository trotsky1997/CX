// SPDX-License-Identifier: Apache-2.0
template<class T>
T identity(T value) { return value; }
int auxiliary() {
    return identity<MissingType>(7);
}
