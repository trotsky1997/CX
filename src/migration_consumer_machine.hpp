// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "machine.hpp"

namespace cx::migration {
// Own a snapshot of the selected package consumer, never a host target
// or an externally borrowed Machine. Publish only after all four copies.
class ConsumerMachine {
    Machine machine_;
    bool present_=false;
public:
    void select(const Machine& source) {
        Machine staged;
        staged.id=source.id;
        staged.os=source.os;
        staged.arch=source.arch;
        staged.abi=source.abi;
        machine_.id.swap(staged.id);
        machine_.os.swap(staged.os);
        machine_.arch.swap(staged.arch);
        machine_.abi.swap(staged.abi);
        present_=true;
    }
    // The returned view is valid only while this selection owner lives.
    const Machine* selected() const noexcept { return present_?&machine_:nullptr; }
};
} // namespace cx::migration
