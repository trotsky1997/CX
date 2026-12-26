// SPDX-License-Identifier: Apache-2.0
extern "C" int archive_unselected_dependency();
extern "C" int archive_unused() {
    return archive_unselected_dependency();
}
