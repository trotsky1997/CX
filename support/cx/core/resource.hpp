#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "resource_slot.hpp"

namespace cx {

// Explicit typed provider: acquire creates one genuinely owned object or
// returns nullptr/throws; release destroys exactly that allocation and must
// not throw. The provider owns its allocation policy and must outlive every
// associated owner. Never silently substitute another provider.
template<class T, class Resource>
class ResourceOwner {
    Resource* resource_;
    T* object_ = nullptr;
    static_assert(noexcept(static_cast<Resource*>(nullptr)->release(static_cast<T*>(nullptr))));

  public:
    explicit ResourceOwner(Resource& resource) noexcept : resource_(&resource) {}
    ResourceOwner(Resource&&) = delete;
    ResourceOwner(const ResourceOwner&) = delete;
    ResourceOwner& operator=(const ResourceOwner&) = delete;

    ResourceOwner(ResourceOwner&& other) noexcept
        : resource_(other.resource_), object_(other.object_) {
        other.object_ = nullptr;
    }
    ResourceOwner& operator=(ResourceOwner&& other) noexcept {
        if (this != &other) {
            reset();
            resource_ = other.resource_;
            object_ = other.object_;
            other.object_ = nullptr;
        }
        return *this;
    }

    ~ResourceOwner() { reset(); }

    // Strong replacement: failure or an exception from acquisition leaves the
    // previous object and resource association unchanged. The provider must
    // return a fresh exclusive allocation (or null) and unwind its own partial
    // acquisition on throw. Same-pointer return is rejected without releasing
    // the still-owned object.
    template<class... Args>
    [[nodiscard]] bool replace(Args&&... args) {
        T* next = resource_->acquire(static_cast<Args&&>(args)...);
        if (!next || next == object_) return false;
        T* old = object_;
        object_ = next;
        if (old) resource_->release(old);
        return true;
    }

    void reset() noexcept {
        T* old = object_;
        object_ = nullptr;
        if (old) resource_->release(old);
    }

    [[nodiscard]] bool empty() const noexcept { return object_ == nullptr; }
    [[nodiscard]] T* get() & noexcept { return object_; }
    [[nodiscard]] const T* get() const & noexcept { return object_; }
    T* get() && = delete;
    const T* get() const && = delete;
    [[nodiscard]] Resource& resource() const & noexcept { return *resource_; }
    Resource& resource() const && = delete;
};

// Explicit heap policy, no host standard-library allocator dependency. A
// failed new-expression destroys/releases its partially constructed allocation
// under the C++ language contract. Deletion must not propagate an exception.
template<class T>
class HeapResource {
  public:
    template<class... Args>
    [[nodiscard]] T* acquire(Args&&... args) {
        return new T(static_cast<Args&&>(args)...);
    }
    void release(T* object) noexcept { delete object; }
};

// Actual one-cell storage policy. This is a resource, not a sequence
// container. Occupancy is independent of the stored value; exhausted acquire
// cannot overwrite the active object. Only the exact live address can release.
class ScalarSlotResource {
    ResourceSlot storage_{0};
    bool occupied_ = false;
  public:
    ScalarSlotResource() noexcept = default;
    ScalarSlotResource(const ScalarSlotResource&) = delete;
    ScalarSlotResource& operator=(const ScalarSlotResource&) = delete;

    [[nodiscard]] int* acquire(int value) noexcept {
        if (occupied_) return nullptr;
        storage_.value = value;
        occupied_ = true;
        return &storage_.value;
    }
    void release(int* object) noexcept {
        if (!occupied_ || object != &storage_.value) return;
        storage_.vacant = 0;
        occupied_ = false;
    }
    [[nodiscard]] bool occupied() const noexcept { return occupied_; }
};

} // namespace cx
