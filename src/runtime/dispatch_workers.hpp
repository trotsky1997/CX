// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/native_worker.hpp>
#include <new>

namespace cxrt::detail {
// The dispatch callable and its context are owned by the enclosing
// frame. This group owns only joinable Native worker handles and their
// bookkeeping records. Each handle's stable lifecycle lease is owned
// by the real provider's Worker record, consumed only by successful
// provider join. This group never copies or releases the token itself;
// no detached worker or general thread API.
class DispatchWorkers {
    struct Record {
        void* handle;
        Record* previous;
    };
    template<class F>
    static void invoke_borrowed(void* argument) noexcept {
        (*static_cast<F*>(argument))();
    }
    Record* head_=nullptr;
    __SIZE_TYPE__ count_=0;

public:
    DispatchWorkers() noexcept=default;
    DispatchWorkers(const DispatchWorkers&)=delete;
    DispatchWorkers& operator=(const DispatchWorkers&)=delete;
    DispatchWorkers(DispatchWorkers&&)=delete;
    DispatchWorkers& operator=(DispatchWorkers&&)=delete;
    ~DispatchWorkers() noexcept {
        // Never permit return/unwind through a frame still borrowed by
        // a possibly live worker. A failed join retains the handle.
        if (!join_all()) __builtin_trap();
    }

    __SIZE_TYPE__ count() const noexcept { return count_; }

    bool try_start(void (*entry)(void*) noexcept,void* argument) noexcept {
        if (!entry) return false;
        // Acquire the bookkeeping storage before starting a worker;
        // failure cannot create an unowned handle.
        void* storage=cxcrt_allocate(sizeof(Record),alignof(Record));
        if (!storage) return false;
        auto* record=::new(storage) Record{nullptr,head_};
        record->handle=cxcrt_launch(entry,argument,0);
        if (!record->handle) {
            record->~Record();
            cxcrt_deallocate(record);
            return false;
        }
        head_=record;
        ++count_;
        return true;
    }

    template<class F>
        requires (noexcept((*static_cast<F*>(nullptr))()))
    bool try_start(F& callable) noexcept {
        return try_start(&invoke_borrowed<F>,__builtin_addressof(callable));
    }

    bool join_all() noexcept {
        while (head_) {
            Record* current=head_;
            if (!cxcrt_join(current->handle)) return false;
            head_=current->previous;
            current->~Record();
            cxcrt_deallocate(current);
            --count_;
        }
        return true;
    }
};
} // namespace cxrt::detail
